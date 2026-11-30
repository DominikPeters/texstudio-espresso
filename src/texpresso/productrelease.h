#ifndef TEXSTUDIO_PRODUCT_RELEASE_H
#define TEXSTUDIO_PRODUCT_RELEASE_H

#include "../productversion.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSysInfo>
#include <QUrl>
#include <QVariant>
#include <QVector>

namespace TeXstudioProductRelease {
inline QVector<int> version(const QString &tag)
{
    static const QRegularExpression pattern("^v?(\\d+)\\.(\\d+)\\.(\\d+)-espresso-([1-9]\\d*)$");
    const auto match = pattern.match(tag);
    if (!match.hasMatch()) return {};
    QVector<int> result;
    for (int i = 1; i <= 4; ++i) {
        bool ok = false;
        const auto number = match.captured(i).toInt(&ok);
        if (!ok) return {};
        result << number;
    }
    return result;
}

inline QJsonObject latestRelease(const QByteArray &bytes, bool includePrereleases)
{
    const auto document = QJsonDocument::fromJson(bytes);
    if (!document.isArray()) return {};
    QJsonObject selected;
    QVector<int> newest;
    for (const auto &entry : document.array()) {
        const auto release = entry.toObject();
        if (release["draft"].toBool() || (!includePrereleases && release["prerelease"].toBool())) continue;
        const auto candidate = release["tag_name"].toString();
        const auto parsed = version(candidate);
        if (!parsed.isEmpty() && (newest.isEmpty() || newest < parsed)) {
            newest = parsed;
            selected = release;
        }
    }
    return selected;
}

inline QString packageSuffix(const QString &platform, const QString &architecture)
{
    if (platform == "windows" && architecture == "x86_64") return "windows-x86_64.zip";
    const bool arm64 = architecture == "arm64" || architecture == "aarch64";
    if (platform == "macos" && arm64) return "macos-arm64.dmg";
    if (platform == "macos" && architecture == "x86_64") return "macos-x86_64.dmg";
    if (platform == "linux" && arm64) return "linux-aarch64.deb";
    if (platform == "linux" && architecture == "x86_64") return "linux-x86_64.deb";
    return {};
}

inline QString currentPackageSuffix()
{
    const QString architecture = QSysInfo::buildCpuArchitecture();
#if defined(Q_OS_MACOS)
    return packageSuffix("macos", architecture);
#elif defined(Q_OS_WIN)
    return packageSuffix("windows", architecture);
#elif defined(Q_OS_LINUX)
    return packageSuffix("linux", architecture);
#else
    return {};
#endif
}

struct Download {
    QUrl url;
    qint64 size = 0;
};

inline Download download(const QJsonObject &release, const QString &suffix)
{
    const QString tag = release["tag_name"].toString();
    if (suffix.isEmpty() || version(tag).isEmpty()) return {};
    const QString fileVersion = tag.startsWith('v') ? tag.mid(1) : tag;
    const QString name = "texstudio-espresso-" + fileVersion + '-' + suffix;
    const QString url = QStringLiteral(TEXSTUDIO_ESPRESSO_RELEASES "/download/") + tag + '/' + name;
    for (const auto &asset : release["assets"].toArray()) {
        const auto item = asset.toObject();
        const qint64 size = item["size"].toVariant().toLongLong();
        if (item["name"].toString() == name && item["state"].toString() == "uploaded"
            && size > 0 && item["browser_download_url"].toString() == url) {
            return {QUrl(url), size};
        }
    }
    return {};
}
}
#endif
