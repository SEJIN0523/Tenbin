// Bridge between the Tenbin engine and the Qt Quick screens.
// SPDX-License-Identifier: MIT
#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QThread>
#include <QTimer>
#include <QVariant>

#include <atomic>
#include <memory>
#include <optional>

#include "json.hpp"
#include "platform.hpp"

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QVariantMap system READ system CONSTANT)
    Q_PROPERTY(QVariantList profiles READ profiles CONSTANT)
    Q_PROPERTY(QVariantMap hardware READ hardware NOTIFY hardwareChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(int progressIndex READ progressIndex NOTIFY progressChanged)
    Q_PROPERTY(int progressTotal READ progressTotal NOTIFY progressChanged)
    Q_PROPERTY(QString phase READ phase NOTIFY progressChanged)
    Q_PROPERTY(QString detail READ detail NOTIFY progressChanged)
    Q_PROPERTY(QVariantList steps READ steps NOTIFY stepsChanged)
    Q_PROPERTY(QVariantMap live READ live NOTIFY liveChanged)
    Q_PROPERTY(bool liveEnabled READ liveEnabled NOTIFY runningChanged)
    Q_PROPERTY(bool separateProcess READ separateProcess CONSTANT)
    Q_PROPERTY(QVariantMap result READ result NOTIFY resultChanged)
    Q_PROPERTY(QString resultPath READ resultPath NOTIFY resultChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    Q_PROPERTY(QString resultsDir READ resultsDir NOTIFY settingsChanged)
    Q_PROPERTY(bool syncConfigured READ syncConfigured NOTIFY settingsChanged)
    Q_PROPERTY(bool syncing READ syncing NOTIFY syncChanged)
    Q_PROPERTY(QString syncLog READ syncLog NOTIFY syncChanged)

public:
    explicit Backend(QObject* parent = nullptr);
    ~Backend() override;

    QString version() const;
    QVariantMap system() const { return system_; }
    QVariantList profiles() const;
    QVariantMap hardware() const { return hardware_; }
    bool running() const { return running_; }
    int progressIndex() const { return progress_index_; }
    int progressTotal() const { return progress_total_; }
    QString phase() const { return phase_; }
    QString detail() const { return detail_; }
    QVariantList steps() const { return steps_; }
    QVariantMap live() const { return live_; }
    bool liveEnabled() const { return live_enabled_; }
    bool separateProcess() const;
    QVariantMap result() const { return result_; }
    QString resultPath() const { return result_path_; }
    QVariantList history() const { return history_; }
    QString resultsDir() const;
    bool syncConfigured() const;
    bool syncing() const { return syncing_; }
    QString syncLog() const { return sync_log_; }

    // profile: smoke/quick/standard/full/stress; tag: ac/battery/""; minutes: stress length;
    // live: draw live sensor graphs while measuring (adds a little load; recorded in the result)
    Q_INVOKABLE void startRun(const QString& profile, const QString& label, const QString& tag, double minutes,
                              bool live = false);
    Q_INVOKABLE void cancelRun();
    Q_INVOKABLE void refreshHistory();
    Q_INVOKABLE void openResult(const QString& path);
    Q_INVOKABLE void loadHardware();
    Q_INVOKABLE QString powerSource() const;
    // [{key, name, runs, last}] for this machine's standard-profile results on a power source
    Q_INVOKABLE QVariantList osGroups(const QString& power);
    Q_INVOKABLE QVariantMap compare(const QString& keyA, const QString& keyB, const QString& power);
    Q_INVOKABLE QVariantMap recommend(const QString& power);
    Q_INVOKABLE void sync();

signals:
    void hardwareChanged();
    void runningChanged();
    void progressChanged();
    void stepsChanged();
    void liveChanged();
    void resultChanged();
    void historyChanged();
    void settingsChanged();
    void syncChanged();
    void runFinished(bool ok, const QString& message);
    void syncFinished(bool ok, const QString& message);

private:
    void setStep(int index, const QVariantMap& fields);
    void startInProcess(const QString& profile, const QString& label, const QString& tag, double minutes);
    void onProcessLine(const QString& line);
    void finishRun(bool saved, bool cancelled, const QString& path, const QString& error);
    void sampleLive();

    QVariantMap system_, hardware_, live_, result_;
    QVariantList steps_, history_;
    QString phase_, detail_, result_path_, sync_log_;
    bool running_ = false, syncing_ = false, live_enabled_ = false;
    QProcess* proc_ = nullptr;
    QString stop_file_, saved_path_;
    int progress_index_ = 0, progress_total_ = 0;
    std::atomic<bool> cancel_{false};
    QThread* worker_ = nullptr;
    QThread* sync_worker_ = nullptr;
    QTimer live_timer_;
    std::optional<tenbin::platform::CpuTimes> last_cpu_;
    std::unique_ptr<tenbin::platform::PowerSensor> sensor_;
    std::optional<double> last_energy_;
    QVariantList cpu_trace_, temp_trace_;
};

// tenbin::json::Value -> QVariant (objects become QVariantMap, arrays QVariantList).
QVariant toVariant(const tenbin::json::Value& v);
