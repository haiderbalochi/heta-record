#include "utilities/Logger.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QTextStream>

Logger& Logger::instance() {
    static Logger inst;
    return inst;
}

Logger::Logger(QObject* parent) : QObject(parent) {}

Logger::~Logger() {
    QMutexLocker locker(&m_mutex);
    if (m_file.isOpen()) {
        m_file.flush();
        m_file.close();
    }
}

void Logger::init(const QString& logFilePath) {
    QMutexLocker locker(&m_mutex);
    if (m_file.isOpen()) {
        m_file.close();
    }
    m_logPath = logFilePath;
    QFileInfo info(m_logPath);
    QDir().mkpath(info.absolutePath());
    m_file.setFileName(m_logPath);
    m_file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);
}

void Logger::log(LogLevel level, const QString& category, const QString& message) {
    const char* levelStr = "INFO";
    switch (level) {
    case LogLevel::Debug:   levelStr = "DEBUG"; break;
    case LogLevel::Info:    levelStr = "INFO "; break;
    case LogLevel::Warning: levelStr = "WARN "; break;
    case LogLevel::Error:   levelStr = "ERROR"; break;
    }

    const QString ts = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    const QString line = QString("[%1] [%2] [%3] %4").arg(ts, levelStr, category, message);

    {
        QMutexLocker locker(&m_mutex);
        m_entries.append(line);
        if (m_entries.size() > kMaxMemoryEntries) {
            m_entries.removeFirst();
        }
        if (m_file.isOpen()) {
            QTextStream out(&m_file);
            out << line << '\n';
            out.flush();
        }
    }

    emit entryAdded(line);
}

QStringList Logger::recentEntries() const {
    QMutexLocker locker(&m_mutex);
    return m_entries;
}

QString Logger::logFilePath() const {
    QMutexLocker locker(&m_mutex);
    return m_logPath;
}

void Logger::clear() {
    QMutexLocker locker(&m_mutex);
    m_entries.clear();
    if (m_file.isOpen()) {
        m_file.resize(0);
    }
}
