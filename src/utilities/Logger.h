#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QMutex>
#include <QFile>

enum class LogLevel {
    Debug,
    Info,
    Warning,
    Error
};

class Logger : public QObject {
    Q_OBJECT
public:
    static Logger& instance();

    void init(const QString& logFilePath);
    void log(LogLevel level, const QString& category, const QString& message);

    QStringList recentEntries() const;
    QString logFilePath() const;
    void clear();

signals:
    void entryAdded(const QString& formattedLine);

private:
    explicit Logger(QObject* parent = nullptr);
    ~Logger() override;

    mutable QMutex m_mutex;
    QStringList m_entries;
    QString m_logPath;
    QFile m_file;
    static constexpr int kMaxMemoryEntries = 1000;
};

#define HETA_LOG_DEBUG(cat, msg) Logger::instance().log(LogLevel::Debug, cat, msg)
#define HETA_LOG_INFO(cat, msg)  Logger::instance().log(LogLevel::Info, cat, msg)
#define HETA_LOG_WARN(cat, msg)  Logger::instance().log(LogLevel::Warning, cat, msg)
#define HETA_LOG_ERR(cat, msg)   Logger::instance().log(LogLevel::Error, cat, msg)
