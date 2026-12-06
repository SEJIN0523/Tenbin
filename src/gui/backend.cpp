// SPDX-License-Identifier: MIT
#include "backend.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <functional>

#include "benchmark.hpp"
#include "library.hpp"
#include "result_tools.hpp"
#include "runner.hpp"
#include "version.hpp"

using namespace tenbin;
namespace fs = std::filesystem;

QVariant toVariant(const json::Value& v) {
    if (v.is_null()) return {};
    if (v.is_bool()) return v.as_bool();
    if (v.is_number()) return v.as_number();
    if (v.is_string()) return QString::fromStdString(v.as_string());
    if (v.is_array()) {
        QVariantList l;
        for (const auto& x : v.as_array()) l.append(toVariant(x));
        return l;
    }
    QVariantMap m;
    for (const auto& [k, x] : v.as_object()) m.insert(QString::fromStdString(k), toVariant(x));
    return m;
}

namespace {

std::string sv(const json::Value& d, const char* path) {
    const auto* v = d.at_path(path);
    return v && v->is_string() ? v->as_string() : std::string();
}

double nv(const json::Value& d, const std::string& path) {
    const auto* v = d.at_path(path);
    return v && v->is_number() ? v->as_number() : -1;
}

std::string local_stamp() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y%m%d-%H%M%S", &tm);
    return buf;
}

QString fmt(double v) { return QString::fromStdString(format_value(v)); }

// The command-line tool shipped next to the GUI starts like a small native
// program, so process-launch results match the CLI.
std::string sibling_cli() {
    const QString dir = QCoreApplication::applicationDirPath();
#ifdef _WIN32
    const QString p = dir + "/tenbin.exe";
#else
    const QString p = dir + "/tenbin";
#endif
    return QFileInfo::exists(p) ? QDir::toNativeSeparators(p).toStdString() : std::string();
}

std::string current_fingerprint() {
    static const std::string fp = sv(platform::hardware_info(), "fingerprint");
    return fp;
}

}  // namespace

// =================================================================== setup
Backend::Backend(QObject* parent) : QObject(parent) {
    json::Value s = system_snapshot("auto");
    system_ = toVariant(s).toMap();
    live_timer_.setInterval(1000);
    connect(&live_timer_, &QTimer::timeout, this, &Backend::sampleLive);
    refreshHistory();
    // Show the newest result of this machine, if any.
    for (const auto& h : history_) {
        const auto m = h.toMap();
        if (m.value("thisMachine").toBool()) {
            openResult(m.value("path").toString());
            break;
        }
    }
}

Backend::~Backend() {
    cancel_ = true;
    if (proc_) {
        proc_->kill();
        proc_->waitForFinished(3000);
    }
    for (QThread* t : {worker_, sync_worker_})
        if (t) {
            t->wait();
            delete t;
        }
}

QString Backend::version() const { return QStringLiteral(TENBIN_VERSION " (" TENBIN_GIT_COMMIT ")"); }

QVariantList Backend::profiles() const {
    QVariantList l;
    for (const auto& p : tenbin::profiles()) {
        if (p.name == "smoke") continue;
        QVariantMap m;
        m["name"] = QString::fromStdString(p.name);
        m["sustained"] = p.sustained_s;
        m["idle"] = p.idle_s;
        l.append(m);
    }
    return l;
}

QString Backend::resultsDir() const {
    return QDir::toNativeSeparators(QString::fromStdString(fs::absolute(results_dir(load_config())).string()));
}

bool Backend::syncConfigured() const { return !load_config().remote.empty(); }

QString Backend::powerSource() const {
    return QString::fromStdString(sv(platform::power_state(), "source"));
}

void Backend::loadHardware() {
    if (!hardware_.isEmpty()) return;
    hardware_ = toVariant(platform::hardware_details()).toMap();
    emit hardwareChanged();
}

// =================================================================== run
void Backend::setStep(int index, const QVariantMap& fields) {
    if (index < 0 || index >= steps_.size()) return;
    QVariantMap m = steps_[index].toMap();
    for (auto it = fields.begin(); it != fields.end(); ++it) m[it.key()] = it.value();
    steps_[index] = m;
    emit stepsChanged();
}

bool Backend::separateProcess() const { return !sibling_cli().empty(); }

// Normal path: the measurement runs in the command-line tool, a separate
// process, exactly as "tenbin run" does. The app only reads one progress line
// per test and, unless live graphs were asked for, draws nothing else.
void Backend::startRun(const QString& profile, const QString& label, const QString& tag, double minutes, bool live) {
    if (running_) return;
    const std::string cli = sibling_cli();
    if (cli.empty()) {
        live_enabled_ = true;
        startInProcess(profile, label, tag, minutes);
        return;
    }
    auto prof = profile_by_name(profile.toStdString());
    if (!prof) return;
    RunOptions opt;
    opt.profile = *prof;
    steps_.clear();
    for (const TestDef* t : select_tests(opt)) {
        QVariantMap m;
        m["id"] = QString::fromStdString(t->id);
        m["title"] = QString::fromStdString(t->title);
        m["category"] = to_string(t->category);
        m["status"] = "todo";
        m["value"] = "";
        steps_.append(m);
    }
    progress_index_ = 0;
    progress_total_ = static_cast<int>(steps_.size());
    phase_ = QStringLiteral("시작 전 안정화 (배경 활동 측정)");
    detail_.clear();
    saved_path_.clear();
    live_enabled_ = live;
    live_.clear();
    cpu_trace_.clear();
    temp_trace_.clear();
    last_cpu_.reset();
    last_energy_.reset();

    stop_file_ = QDir::temp().filePath(QString("tenbin-stop-%1.flag").arg(QCoreApplication::applicationPid()));
    QFile::remove(stop_file_);
    QStringList args = {"run", "--profile", profile, "--progress", "--quiet", "--frontend",
                        live ? "gui-live" : "gui-quiet", "--stop-file", stop_file_};
    if (!label.trimmed().isEmpty()) args << "--label" << label.trimmed();
    if (!tag.isEmpty()) args << "--tag" << tag;
    if (profile == "stress" && minutes > 0) args << "--minutes" << QString::number(minutes);

    proc_ = new QProcess(this);
    proc_->setProcessChannelMode(QProcess::SeparateChannels);
    connect(proc_, &QProcess::readyReadStandardOutput, this, [this] {
        while (proc_ && proc_->canReadLine()) onProcessLine(QString::fromUtf8(proc_->readLine()).trimmed());
    });
    connect(proc_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus st) {
        while (proc_->canReadLine()) onProcessLine(QString::fromUtf8(proc_->readLine()).trimmed());
        const QString err = QString::fromUtf8(proc_->readAllStandardError()).trimmed();
        const bool cancelled = QFile::exists(stop_file_);
        QFile::remove(stop_file_);
        proc_->deleteLater();
        proc_ = nullptr;
        const bool saved = st == QProcess::NormalExit && code == 0 && !saved_path_.isEmpty();
        finishRun(saved, cancelled, saved_path_, err.isEmpty() ? QStringLiteral("측정 프로그램이 비정상 종료했어요.") : err);
    });

    running_ = true;
    emit stepsChanged();
    emit progressChanged();
    emit runningChanged();
    if (live_enabled_) {
        sensor_ = platform::open_power_sensor("auto").sensor;
        live_timer_.start();
    }
    proc_->start(QString::fromStdString(cli), args);
}

void Backend::onProcessLine(const QString& line) {
    if (line.startsWith("@start ")) {
        const QStringList p = line.split(' ');
        if (p.size() >= 4) {
            progress_index_ = p[1].toInt();
            progress_total_ = p[2].toInt();
            phase_ = p[3];
            const TestDef* def = find_test(p[3].toStdString());
            detail_ = def ? to_string(def->category) : QString();
            setStep(progress_index_ - 1, {{"status", "now"}});
            emit progressChanged();
        }
    } else if (line.startsWith("@done ")) {
        const QStringList p = line.split(' ');
        if (p.size() >= 7) {
            const QString status = p[4];
            QString value = status == "ok" ? p[5] + " " + p.mid(6).join(' ')
                                           : (status == "skipped" ? QStringLiteral("건너뜀") : QStringLiteral("실패"));
            setStep(p[1].toInt() - 1, {{"status", status == "ok" ? QString("done") : status}, {"value", value}});
        }
    } else if (line.startsWith("@log ")) {
        const QString text = line.mid(5).trimmed();
        if (!text.startsWith("[") && !text.startsWith("Tenbin") && !text.contains(" (median") &&
            !text.contains(" (mean") && !text.contains(" (p9") && !text.contains(" (derived")) {
            detail_ = text;
            emit progressChanged();
        }
    } else if (line.startsWith("@saved ")) {
        saved_path_ = line.mid(7).trimmed();
    }
}

void Backend::finishRun(bool saved, bool cancelled, const QString& path, const QString& error) {
    live_timer_.stop();
    sensor_.reset();
    running_ = false;
    phase_.clear();
    emit runningChanged();
    emit progressChanged();
    refreshHistory();
    if (saved) openResult(path);
    emit runFinished(saved && !cancelled,
                     saved ? (cancelled ? QStringLiteral("중단했어요. 여기까지의 결과는 저장했어요.") : path) : error);
}

void Backend::startInProcess(const QString& profile, const QString& label, const QString& tag, double minutes) {
    auto prof = profile_by_name(profile.toStdString());
    if (!prof) return;

    RunOptions opt;
    opt.profile = *prof;
    opt.label = label.trimmed().toStdString();
    if (!tag.isEmpty()) opt.tags.push_back(tag.toStdString());
    opt.minutes = minutes;
    opt.frontend = "gui";   // fallback: measured inside the app
    opt.noop_exe = sibling_cli();
    opt.cancel = &cancel_;
    opt.command_line = "tenbin-gui run --profile " + opt.profile.name;
    cancel_ = false;

    steps_.clear();
    for (const TestDef* t : select_tests(opt)) {
        QVariantMap m;
        m["id"] = QString::fromStdString(t->id);
        m["title"] = QString::fromStdString(t->title);
        m["category"] = to_string(t->category);
        m["status"] = "todo";
        m["value"] = "";
        steps_.append(m);
    }
    progress_index_ = 0;
    progress_total_ = static_cast<int>(steps_.size());
    phase_ = QStringLiteral("준비 중");
    detail_.clear();
    running_ = true;
    cpu_trace_.clear();
    temp_trace_.clear();
    last_cpu_.reset();
    last_energy_.reset();
    sensor_ = platform::open_power_sensor("auto").sensor;
    emit stepsChanged();
    emit progressChanged();
    emit runningChanged();
    live_timer_.start();   // in-process runs are marked "gui" anyway

    opt.on_test_start = [this](int idx, int total, const TestDef& t) {
        const QString title = QString::fromStdString(t.id);
        const QString cat = to_string(t.category);
        QMetaObject::invokeMethod(this, [this, idx, total, title, cat] {
            progress_index_ = idx;
            progress_total_ = total;
            phase_ = title;
            detail_ = cat;
            setStep(idx - 1, {{"status", "now"}});
            emit progressChanged();
        }, Qt::QueuedConnection);
    };
    opt.on_test_done = [this](int idx, int, const json::Value& e) {
        const QString status = QString::fromStdString(sv(e, "status"));
        QString value;
        if (status == "ok") value = fmt(nv(e, "value")) + " " + QString::fromStdString(sv(e, "unit"));
        else value = status == "skipped" ? QStringLiteral("건너뜀") : QStringLiteral("실패");
        QMetaObject::invokeMethod(this, [this, idx, status, value] {
            setStep(idx - 1, {{"status", status == "ok" ? QString("done") : status}, {"value", value}});
        }, Qt::QueuedConnection);
    };

    worker_ = QThread::create([this, opt] {
        Logger log = [this](const std::string& s) {
            const QString line = QString::fromStdString(s).trimmed();
            QMetaObject::invokeMethod(this, [this, line] {
                if (line.startsWith("settling")) phase_ = QStringLiteral("시작 전 안정화 (배경 활동 측정)");
                else if (!line.startsWith("[")) detail_ = line;
                emit progressChanged();
            }, Qt::QueuedConnection);
        };
        json::Value doc = run_benchmark(opt, log);
        const std::string path = result_path(results_dir(load_config()), doc, local_stamp());
        std::error_code ec;
        fs::create_directories(fs::path(path).parent_path(), ec);
        std::string err;
        const bool saved = save_text(path, doc.dump(), &err);
        const bool cancelled = doc.at_path("run.cancelled") && doc.at_path("run.cancelled")->is_bool() &&
                               doc.at_path("run.cancelled")->as_bool();
        const QString qpath = QString::fromStdString(path);
        const QString qerr = QString::fromStdString(err);
        QMetaObject::invokeMethod(this, [this, saved, cancelled, qpath, qerr] {
            worker_->wait();
            worker_->deleteLater();
            worker_ = nullptr;
            finishRun(saved, cancelled, qpath, qerr);
        }, Qt::QueuedConnection);
    });
    worker_->start();
}

void Backend::cancelRun() {
    cancel_ = true;
    if (!stop_file_.isEmpty()) {
        QFile f(stop_file_);
        f.open(QIODevice::WriteOnly);   // the CLI stops after the current test
    }
    detail_ = QStringLiteral("지금 테스트가 끝나면 멈춰요...");
    emit progressChanged();
}

void Backend::sampleLive() {
    QVariantMap m;
    if (auto c = platform::read_cpu_times()) {
        if (last_cpu_) {
            const double busy = platform::cpu_busy_percent(*last_cpu_, *c);
            m["cpu"] = busy;
            cpu_trace_.append(busy);
        }
        last_cpu_ = c;
    }
    if (auto f = platform::cpu_freq_mhz()) m["freqMhz"] = *f;
    if (auto t = platform::cpu_temp_c()) {
        m["tempC"] = *t;
        temp_trace_.append(*t);
    }
    if (sensor_) {
        if (sensor_->cumulative()) {
            auto e = sensor_->read_energy_j();
            if (e && last_energy_) m["powerW"] = *e - *last_energy_;   // 1 s interval
            last_energy_ = e;
        } else if (auto p = sensor_->read_power_w()) {
            m["powerW"] = *p;
        }
    }
    while (cpu_trace_.size() > 60) cpu_trace_.removeFirst();
    while (temp_trace_.size() > 60) temp_trace_.removeFirst();
    m["cpuTrace"] = cpu_trace_;
    m["tempTrace"] = temp_trace_;
    live_ = m;
    emit liveChanged();
}

// =================================================================== library
void Backend::refreshHistory() {
    history_.clear();
    auto all = scan_results(results_dir(load_config()));
    const std::string here = current_fingerprint();
    for (auto it = all.rbegin(); it != all.rend(); ++it) {
        const auto& d = it->doc;
        QVariantMap m;
        m["path"] = QString::fromStdString(it->path);
        m["date"] = QString::fromStdString(sv(d, "run.started_at"));
        m["profile"] = QString::fromStdString(sv(d, "run.profile"));
        m["power"] = QString::fromStdString(sv(d, "system.power.source"));
        m["os"] = QString::fromStdString(os_display(d));
        m["label"] = QString::fromStdString(sv(d, "run.label"));
        m["machine"] = QString::fromStdString(machine_display(d));
        m["thisMachine"] = sv(d, "system.hardware.fingerprint") == here;
        m["performance"] = nv(d, "scores.performance.value");
        m["efficiency"] = nv(d, "scores.efficiency.value");
        m["responsiveness"] = nv(d, "scores.responsiveness.value");
        history_.append(m);
    }
    emit historyChanged();
    emit settingsChanged();
}

void Backend::openResult(const QString& path) {
    std::string err;
    auto doc = load_result(path.toStdString(), &err);
    if (!doc) return;
    result_ = toVariant(*doc).toMap();
    result_path_ = path;
    emit resultChanged();
}

QVariantList Backend::osGroups(const QString& power) {
    QVariantList out;
    auto all = scan_results(results_dir(load_config()));
    Selection sel;
    sel.power = power.toStdString();
    resolve_selection(all, current_fingerprint(), sel);
    for (const auto& [key, runs] : group_by_os(all, sel)) {
        QVariantMap m;
        m["key"] = QString::fromStdString(key);
        m["name"] = QString::fromStdString(os_display(*runs.front()));
        m["runs"] = static_cast<int>(runs.size());
        m["last"] = QString::fromStdString(sv(*runs.front(), "run.started_at"));
        out.append(m);
    }
    return out;
}

QVariantMap Backend::compare(const QString& keyA, const QString& keyB, const QString& power) {
    QVariantMap out;
    auto all = scan_results(results_dir(load_config()));
    Selection sel;
    sel.power = power.toStdString();
    resolve_selection(all, current_fingerprint(), sel);
    std::vector<const json::Value*> ra, rb;
    for (const auto& [key, runs] : group_by_os(all, sel)) {
        if (QString::fromStdString(key) == keyA) ra = runs;
        if (QString::fromStdString(key) == keyB) rb = runs;
    }
    if (ra.empty() || rb.empty()) return out;
    const json::Value ma = merge_runs(ra), mb = merge_runs(rb);
    CompareOptions o;
    o.as_json = true;
    json::Value c = json::parse(compare_results(ma, mb, o));
    out = toVariant(c).toMap();
    out["nameA"] = QString::fromStdString(os_display(ma));
    out["nameB"] = QString::fromStdString(os_display(mb));
    out["runsA"] = static_cast<int>(ra.size());
    out["runsB"] = static_cast<int>(rb.size());
    out["profile"] = QString::fromStdString(sel.profile);
    // Test titles for display.
    QVariantList tests = out["tests"].toList();
    for (auto& t : tests) {
        QVariantMap m = t.toMap();
        if (const TestDef* def = find_test(m["id"].toString().toStdString())) {
            m["title"] = QString::fromStdString(def->title);
            m["category"] = to_string(def->category);
            m["higher"] = def->direction == Direction::higher_is_better;
        }
        t = m;
    }
    out["tests"] = tests;
    return out;
}

QVariantMap Backend::recommend(const QString& power) {
    QVariantMap out;
    auto all = scan_results(results_dir(load_config()));
    Selection sel;
    sel.power = power.toStdString();
    resolve_selection(all, current_fingerprint(), sel);
    auto groups = group_by_os(all, sel);
    std::vector<std::pair<std::string, json::Value>> merged;
    QStringList notes;
    std::vector<std::string> methods;
    bool few = false;
    for (const auto& [key, runs] : groups) {
        merged.push_back({os_display(*runs.front()), merge_runs(runs)});
        out["machine"] = QString::fromStdString(machine_display(*runs.front()));
        methods.push_back(sv(*runs.front(), "system.sensors.power.method"));
        few = few || runs.size() < 3;
    }
    out["profile"] = QString::fromStdString(sel.profile);
    out["power"] = QString::fromStdString(sel.power);
    out["systems"] = static_cast<int>(groups.size());
    QVariantList presets;
    bool partial = false;
    for (const auto& p : tenbin::presets()) {
        QVariantMap pm;
        pm["id"] = p.id;
        pm["weights"] = QVariantList{p.w_perf, p.w_eff, p.w_resp};
        QVariantList rows;
        for (const auto& r : rank_systems(merged, p)) {
            QVariantMap rm;
            rm["os"] = QString::fromStdString(r.os);
            rm["total"] = r.total;
            rm["performance"] = r.perf;
            rm["efficiency"] = r.eff;
            rm["responsiveness"] = r.resp;
            rm["rank"] = r.rank;
            rm["tied"] = r.tied;
            rm["runs"] = r.runs;
            rm["partial"] = r.eff_partial;
            partial = partial || r.eff_partial;
            rows.append(rm);
        }
        pm["rows"] = rows;
        presets.append(pm);
    }
    out["presets"] = presets;
    if (partial) notes << "partial";
    if (few) notes << "few";
    if (std::adjacent_find(methods.begin(), methods.end(), std::not_equal_to<>()) != methods.end())
        notes << "methods";
    out["notes"] = notes;
    return out;
}

void Backend::sync() {
    if (syncing_) return;
    syncing_ = true;
    sync_log_.clear();
    emit syncChanged();
    sync_worker_ = QThread::create([this] {
        LogFn log = [this](const std::string& s) {
            const QString line = QString::fromStdString(s);
            QMetaObject::invokeMethod(this, [this, line] {
                sync_log_ += line + "\n";
                emit syncChanged();
            }, Qt::QueuedConnection);
        };
        SyncOutcome r = sync_now(true, log);
        const bool ok = r.ok;
        const QString msg = QString::fromStdString(r.message);
        QMetaObject::invokeMethod(this, [this, ok, msg] {
            sync_log_ += msg + "\n";
            syncing_ = false;
            emit syncChanged();
            refreshHistory();
            emit syncFinished(ok, msg);
            sync_worker_->wait();
            sync_worker_->deleteLater();
            sync_worker_ = nullptr;
        }, Qt::QueuedConnection);
    });
    sync_worker_->start();
}
