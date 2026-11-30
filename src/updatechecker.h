#ifndef Header_UpdateChecker
#define Header_UpdateChecker

#include "mostQtHeaders.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrl>
#include "utilsVersion.h"
#include <QLocale>

class UpdateChecker : public QObject
{
	Q_OBJECT

public:
	~UpdateChecker();

	static UpdateChecker *instance();

	static QString lastCheckAsString();
	QString latestVersion() {
#ifdef TEXSTUDIO_TEXPRESSO
        return latestProductTag;
#else
        return latestStableVersion.versionNumber;
#endif
    }  // returns the version number retrieved in last check(), empty if no check has been performed so far
	void autoCheck();
	void check(bool m_silent = true, int currentComboBoxUpdateLevel = -1);
    void checkForUpdates();
#ifdef TEXSTUDIO_SPARKLE
    bool usesSparkle() const;
    void applySparkleSettings();
#endif

signals:
	void dataParsed(QString versionNumber);
	void checkCompleted();

private:
	UpdateChecker();
	UpdateChecker(const UpdateChecker &);
	UpdateChecker &operator=(const UpdateChecker &);

	static UpdateChecker *m_Instance;

	QNetworkAccessManager *networkManager;
	QString latestProductTag;
    Version latestStableVersion;
	Version latestReleaseCandidateVersion;
	Version latestDevVersion;

    void onRequestCompleted(QNetworkReply *reply, bool silent, int updateLevel);
    void parseData(const QByteArray &data);
    void checkForNewVersion(bool silent, int updateLevel);
    void notify(QString message, const QUrl &download = {}, const QString &downloadLabel = {});
};

#endif // UPDATECHECKER_H
