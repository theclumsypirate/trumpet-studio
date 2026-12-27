#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QString>

// Runtime asset / soundfont lookup. When running from a bundled AppImage the
// files live next to the executable (usr/bin -> ../share/trumpet-studio), while
// a plain build tree falls back to the compile-time source paths.
namespace AppPaths {

inline QString assetDir()
{
    const QString env = qEnvironmentVariable("ASSET_DIR");
    if (!env.isEmpty() && QDir(env).exists())
        return env;

    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        const QString bundled = QDir(appDir).absoluteFilePath(
            QStringLiteral("../share/trumpet-studio/assets"));
        if (QDir(bundled).exists())
            return QDir(bundled).absolutePath();
    }

#ifdef ASSET_DIR
    return QStringLiteral(ASSET_DIR);
#else
    return QStringLiteral(".");
#endif
}

inline QString asset(const char *name)
{
    return assetDir() + QLatin1Char('/') + QString::fromLatin1(name);
}

inline QString soundFont()
{
    const QString env = qEnvironmentVariable("SF2_PATH");
    if (!env.isEmpty() && QFileInfo::exists(env))
        return env;

    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        const QString bundled = QDir(appDir).absoluteFilePath(
            QStringLiteral("../share/trumpet-studio/trumpet_collection.sf2"));
        if (QFileInfo::exists(bundled))
            return QDir::cleanPath(bundled);
    }

#ifdef SF2_PATH
    return QStringLiteral(SF2_PATH);
#else
    return QString();
#endif
}

} // namespace AppPaths
