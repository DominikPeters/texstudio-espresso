#include <QtTest>
#include "../productrelease.h"

class ProductReleaseTest : public QObject {
    Q_OBJECT
private slots:
    void versions() {
        using namespace TeXstudioProductRelease;
        QVERIFY(version("4.9.9").isEmpty());
        QVERIFY(version("4.9.9-espresso-0").isEmpty());
        QVERIFY(version("4.9.9-espresso-999999999999").isEmpty());
        QVERIFY(version("4.9.9-espresso-1") < version("4.9.9-espresso-10"));
        QVERIFY(version("4.9.9-espresso-10") < version("4.10.0-espresso-1"));
        QCOMPARE(version("v4.9.9-espresso-1"), version("4.9.9-espresso-1"));
    }
    void releases() {
        const QByteArray response = R"JSON([
          {"tag_name":"4.10.0-espresso-1","draft":true},
          {"tag_name":"4.9.9-espresso-20","prerelease":true},
          {"tag_name":"4.9.9-espresso-3"},
          {"tag_name":"9.0.0"},
          {"tag_name":"4.9.9-espresso-10"}
        ])JSON";
        using namespace TeXstudioProductRelease;
        QCOMPARE(latestRelease(response, false)["tag_name"].toString(), QString("4.9.9-espresso-10"));
        QCOMPARE(latestRelease(response, true)["tag_name"].toString(), QString("4.9.9-espresso-20"));
        QVERIFY(latestRelease("{\"message\":\"API error\"}", true).isEmpty());
        QVERIFY(latestRelease("[]", false).isEmpty());
    }

    void releaseDownloads()
    {
        using namespace TeXstudioProductRelease;
        const QString tag = "4.9.10-espresso-2";
        const QString prefix = QStringLiteral(TEXSTUDIO_ESPRESSO_RELEASES "/download/") + tag + '/';
        const QStringList suffixes{"macos-arm64.dmg", "macos-x86_64.dmg", "windows-x86_64.zip",
                                   "linux-aarch64.deb", "linux-x86_64.deb"};
        QJsonArray assets;
        for (const auto &suffix : suffixes) {
            const QString name = "texstudio-espresso-" + tag + '-' + suffix;
            assets.append(QJsonObject{{"name", name}, {"browser_download_url", prefix + name},
                                       {"state", "uploaded"}, {"size", 123456789}});
        }
        const QJsonObject release{{"tag_name", tag}, {"assets", assets}};
        const QStringList targets{packageSuffix("macos", "arm64"), packageSuffix("macos", "x86_64"),
                                  packageSuffix("windows", "x86_64"), packageSuffix("linux", "aarch64"),
                                  packageSuffix("linux", "x86_64")};
        QCOMPARE(targets, suffixes);
        for (const auto &suffix : targets) {
            const auto package = download(release, suffix);
            QCOMPARE(package.url, QUrl(prefix + "texstudio-espresso-" + tag + '-' + suffix));
            QCOMPARE(package.size, qint64(123456789));
        }
        QVERIFY(download(release, packageSuffix("linux", "riscv64")).url.isEmpty());
        QVERIFY(download(release, "windows-arm64.zip").url.isEmpty());
        auto redirected = assets.at(0).toObject();
        redirected["browser_download_url"] = "https://example.org/package.dmg";
        QVERIFY(download(QJsonObject{{"tag_name", tag}, {"assets", QJsonArray{redirected}}},
                         targets[0]).url.isEmpty());
    }
};
QTEST_GUILESS_MAIN(ProductReleaseTest)
#include "productrelease_test.moc"
