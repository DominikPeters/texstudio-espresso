#include "updatechecker.h"
#include "smallUsefulFunctions.h"
#include "utilsVersion.h"
#ifdef TEXSTUDIO_TEXPRESSO
#include "texpresso/productrelease.h"
#endif
#include "configmanager.h"
#ifdef TEXSTUDIO_SPARKLE
#include "texpresso/sparkleupdater.h"
#endif
#include <QPushButton>
#include <QNetworkProxyFactory>
#include <QMutex>
#if QT_VERSION_MAJOR>5
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#endif

UpdateChecker *UpdateChecker::m_Instance = nullptr;

UpdateChecker::UpdateChecker() :
    QObject(nullptr), networkManager(nullptr)
{
	QNetworkProxyFactory::setUseSystemConfiguration(true);
}

UpdateChecker::~UpdateChecker()
{
    m_Instance = nullptr;
}

QString UpdateChecker::lastCheckAsString()
{
    QDateTime lastCheck = ConfigManager::getInstance()->getOption("Update/LastCheck").toDateTime();
#ifdef TEXSTUDIO_SPARKLE
    const auto lastSparkleCheck = TexpressoSparkle::lastCheck();
    if (instance()->usesSparkle() && lastSparkleCheck.isValid()
        && (!lastCheck.isValid() || lastCheck < lastSparkleCheck))
        lastCheck = lastSparkleCheck;
#endif
	return lastCheck.isValid() ? QLocale().toString(lastCheck, QLocale::ShortFormat) : tr("Never", "last update");
}

void UpdateChecker::autoCheck()
{
#ifdef TEXSTUDIO_SPARKLE
    if (usesSparkle()) {
        applySparkleSettings();
        return;
    }
#endif
	ConfigManagerInterface *cfg  = ConfigManager::getInstance();
	bool autoCheck = cfg->getOption("Update/AutoCheck").toBool();
	if (autoCheck) {
		QDateTime lastCheck = cfg->getOption("Update/LastCheck").toDateTime();
		int checkInterval = cfg->getOption("Update/AutoCheckInvervalDays").toInt();
		if (!lastCheck.isValid() || lastCheck.addDays(checkInterval) < QDateTime::currentDateTime()) {
			check();
		}
	}

}

#ifdef TEXSTUDIO_SPARKLE
bool UpdateChecker::usesSparkle() const
{
    return TexpressoSparkle::available();
}

void UpdateChecker::applySparkleSettings()
{
    if (!usesSparkle()) return;
    const auto cfg = ConfigManager::getInstance();
    TexpressoSparkle::configure(cfg->getOption("Update/AutoCheck").toBool(),
                               cfg->getOption("Update/AutoCheckInvervalDays").toInt(),
                               this);
}
#endif

void UpdateChecker::checkForUpdates()
{
#ifdef TEXSTUDIO_SPARKLE
    if (usesSparkle()) {
        applySparkleSettings();
        TexpressoSparkle::check();
        return;
    }
#endif
    check(false);
}

void UpdateChecker::check(bool silent, int updateLevel)
{
    // Create lazily to avoid network setup delaying startup.
    if (!networkManager) networkManager = new QNetworkAccessManager(this);
#ifdef TEXSTUDIO_TEXPRESSO
    QNetworkRequest request(QUrl("https://api.github.com/repos/DominikPeters/texstudio-espresso/releases?per_page=100"));
#else
    QNetworkRequest request(QUrl("https://api.github.com/repos/texstudio-org/texstudio/git/refs/tags"));
#endif
	request.setRawHeader("User-Agent", TEXSTUDIO " Update Checker");
	QNetworkReply *reply = networkManager->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, silent, updateLevel] {
        onRequestCompleted(reply, silent, updateLevel);
    });
}

void UpdateChecker::onRequestCompleted(QNetworkReply *reply, bool silent, int updateLevel)
{
    const QByteArray data = reply->readAll();
    const auto error = reply->error();
    QString errorMessage = error == QNetworkReply::NoError ? QString() : reply->errorString();
    reply->deleteLater();
    if (error != QNetworkReply::NoError) {
        if (silent) return;
#if QT_VERSION_MAJOR>5
        const QString detail = QJsonDocument::fromJson(data).object()["message"].toString();
        if (!detail.isEmpty()) errorMessage += "\n" + detail;
#endif
        UtilsUi::txsCritical(tr("Update check failed with error:\n") + errorMessage);
        return;
    }
    const int level = updateLevel >= 0 ? updateLevel
        : ConfigManager::getInstance()->getOption("Update/UpdateLevel").toInt();
#ifdef TEXSTUDIO_TEXPRESSO
    bool includePrereleases = level > 0;
#ifdef TEXSTUDIO_SPARKLE
    if (usesSparkle()) includePrereleases = false;
#endif
    const auto release = TeXstudioProductRelease::latestRelease(data, includePrereleases);
    const QString tag = release["tag_name"].toString();
    latestProductTag = tag;
    emit dataParsed(tag.isEmpty() ? tr("No matching release published yet") : tag);
    if (updateLevel == -2) return; // About only displays the latest release.
    ConfigManager::getInstance()->setOption("Update/LastCheck", QDateTime::currentDateTime());
    emit checkCompleted();
    const auto current = TeXstudioProductRelease::version(QStringLiteral(TXSVERSION));
    if (!tag.isEmpty() && current < TeXstudioProductRelease::version(tag)) {
        const auto package = TeXstudioProductRelease::download(release, TeXstudioProductRelease::currentPackageSuffix());
        const QString label = package.size > 0
            ? tr("Download (%1 MB)").arg(QLocale().toString(package.size / 1000000.0, 'f', 0)) : QString();
        const QString releaseUrl = QStringLiteral(TEXSTUDIO_ESPRESSO_RELEASES "/tag/") + tag;
        notify(tr("TeXstudio Espresso %1 is available.").arg(tag.toHtmlEscaped())
               + "<br><a href=\"" + releaseUrl.toHtmlEscaped() + "\">" + tr("View release notes and downloads") + "</a>",
               package.url, label);
    } else if (!silent) {
        UtilsUi::txsInformation(tag.isEmpty() ? tr("No matching TeXstudio Espresso release has been published yet.")
            : tr("Your TeXstudio Espresso version %1 is up-to-date.").arg(QStringLiteral(TXSVERSION)));
    }
#else
    parseData(data);
    if (updateLevel != -2) checkForNewVersion(silent, level);
#endif
}

void UpdateChecker::parseData(const QByteArray &data)
{
    // parsing of github api result (tags)
    QString result=QString(data);
	QStringList items = Version::parseGitData(result);
    QStringList tags;
    foreach(const QString& item, items){
		int pos = item.indexOf("\"ref\":\"refs/tags/");	// "\"ref\":\"refs/tags/" has length 17
        if(pos>=0){
            QString zw = item.mid(pos+17, item.indexOf("\"", pos+17) - (pos+17));
//			qDebug() << zw;
            tags<<zw;
        }
    }
    bool rcFound = false;
    bool devFound = false;
    for(int j=tags.length()-1;j>=0;j--){
        QString tag=tags.value(j);
        QStringList parts = Version::stringVersion2Parts(tag);
//		qDebug() << parts[0] << parts[1] << parts[2] << parts[3];
		if (!parts.isEmpty()) {
            QString ver = parts[0];
            QString type = parts[1];
            int revision = parts[2].toInt();
            if (!rcFound && type.toLower() == "rc"){
                rcFound = true;
                Version v( ver, type, revision);
                latestReleaseCandidateVersion = v;
            }
            if (!devFound && ( type.toLower() == "beta" || type.toLower() == "alpha" )){
                devFound = true;
                Version v( ver, type, revision);
                latestDevVersion = v;
            }
            if (type.isEmpty() || type.toLower() == "stable"){
                Version v( ver, "stable", revision);
                latestStableVersion = v;
                if (latestStableVersion.isValid())
                    emit dataParsed(latestStableVersion.versionNumber);
                if (!latestDevVersion.isValid())
                    latestDevVersion = v;
                if (!latestReleaseCandidateVersion.isValid())
                    latestReleaseCandidateVersion = v;
                break; // all other versions are older, so abort after first release
            }
        }
    }
}

void UpdateChecker::checkForNewVersion(bool silent, int updateLevel)
{
	bool checkReleaseCandidate = updateLevel >= 1;
	bool checkDevVersions = updateLevel >= 2;
	Version currentVersion = Version::current();
	QString downloadAddress = "https://texstudio.org";
	QString downloadAddressGit = "https://github.com/texstudio-org/texstudio/releases";

	if (!currentVersion.isValid() && !latestReleaseCandidateVersion.isValid() && !latestDevVersion.isValid()) {
		if (!silent) UtilsUi::txsWarning(tr("Update check failed (invalid update file format)."));
		return;
	}
	while (true) {  // single control loop, used be able to break the control flow when some new version is detected
		if (checkReleaseCandidate && !latestReleaseCandidateVersion.isEmpty()) {
			if (!latestReleaseCandidateVersion.isValid()) {
				if (!silent) UtilsUi::txsWarning(tr("Update check for release candidate failed (invalid update file format)."));
			}
			if (latestReleaseCandidateVersion > currentVersion && latestReleaseCandidateVersion > latestStableVersion) {
                notify(QString(tr("A new release candidate of TeXstudio is available.")+"<br><table><tr><td>"+
                                tr("Current version:")+"</td><td>%1</td></tr>"+
                                "<tr><td>"+tr("Latest stable version:")+"</td><td>%2</td></tr>"+
                               "<tr><td>"+tr("Release candidate:")+"</td><td>%3</td></tr></table><br><br>"+
                                tr("You can download it from the %1 TeXstudio website").arg(QString("<a href='%1'>").arg(downloadAddressGit))+"</a>."
                        )
						.arg(Version::versionToString(currentVersion),
							Version::versionToString(latestStableVersion),
                            Version::versionToString(latestReleaseCandidateVersion))
				);
				break;
			}
		}
		if (checkDevVersions && !latestDevVersion.isEmpty()) {
			if (!latestDevVersion.isValid()) {
				if (!silent) UtilsUi::txsWarning(tr("Update check for development version failed (invalid update file format)."));
			}
			if (latestDevVersion > currentVersion && (latestStableVersion.isEmpty() || latestDevVersion > latestStableVersion)) {
                notify(QString(tr("A new development version of TeXstudio is available.")+"<br><table><tr><td>"+
                                tr("Current version:")+"    </td><td>%1</td></tr>"+
                                "<tr><td>"+tr("Latest stable version:")+"</td><td>%2</td></tr>"+
                                "<tr><td>"+tr("Latest development version:")+"</td><td>%3</td></tr></table><br><br>"+
                                tr("You can download it from the %1 TeXstudio website").arg(QString("<a href='%1'>").arg(downloadAddressGit))+"</a>."
                        )
						.arg(Version::versionToString(currentVersion),
							Version::versionToString(latestStableVersion),
                            Version::versionToString(latestDevVersion))
				);
				break;
			}
		}
		if (!latestStableVersion.isEmpty()) {
			if (!latestStableVersion.isValid()) {
				if (!silent) UtilsUi::txsWarning(tr("Update check for stable version failed (invalid update file format)."));
			}
			if (latestStableVersion > currentVersion) {
                notify(QString(tr("A new stable version of TeXstudio is available.")+"<br><table><tr><td>"+
                                tr("Current version:")+"</td><td>%1</td></tr>"+
                                "<tr><td>"+tr("Latest stable version:")+"</td><td>%2</td></tr></table><br><br>"+
                                tr("You can download it from the %1 TeXstudio website").arg(QString("<a href='%1'>").arg(downloadAddressGit))+"</a>."
                        )
						.arg(Version::versionToString(currentVersion),
                            Version::versionToString(latestStableVersion))
				);
			} else {
				if (!silent) {
					UtilsUi::txsInformation(tr("Your TeXstudio version %1 is up-to-date.").arg(Version::versionToString(currentVersion)));
				}
			}
			break;
		} else {
            if (!silent) UtilsUi::txsInformation(tr("Failure to find current TeXstudio versions."));
		}
		break;
	}

	ConfigManager::getInstance()->setOption("Update/LastCheck", QDateTime::currentDateTime());
	emit checkCompleted();
}

void UpdateChecker::notify(QString message, const QUrl &download, const QString &downloadLabel)
{
	QMessageBox msgBox;
	msgBox.setWindowTitle(QStringLiteral(TEXSTUDIO) + tr(" Update"));
	msgBox.setTextFormat(Qt::RichText);
	msgBox.setText(message);
    msgBox.setStandardButtons(download.isEmpty() ? QMessageBox::Ok : QMessageBox::Close);
    QPushButton *downloadButton = download.isEmpty() ? nullptr : msgBox.addButton(downloadLabel, QMessageBox::AcceptRole);
    if (downloadButton) msgBox.setDefaultButton(downloadButton);
	msgBox.setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
	msgBox.exec();
    if (downloadButton && msgBox.clickedButton() == downloadButton)
        QDesktopServices::openUrl(download);
}

UpdateChecker *UpdateChecker::instance()
{
	static QMutex mutex;
	mutex.lock();
	if (!m_Instance)
		m_Instance = new UpdateChecker();
	mutex.unlock();
	return m_Instance;
}
