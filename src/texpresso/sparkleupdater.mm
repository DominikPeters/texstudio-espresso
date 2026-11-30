#include "sparkleupdater.h"
#include "../updatechecker.h"

#include <QGuiApplication>
#include <QPointer>

#import <Sparkle/Sparkle.h>

@interface TexpressoSparkleDelegate : NSObject <SPUUpdaterDelegate> {
@public
    QPointer<UpdateChecker> owner;
}
@end

@implementation TexpressoSparkleDelegate
- (void)updater:(SPUUpdater *)updater didFinishUpdateCycleForUpdateCheck:(SPUUpdateCheck)check error:(NSError *)error
{
    Q_UNUSED(updater)
    Q_UNUSED(check)
    Q_UNUSED(error)
    if (owner) emit owner->checkCompleted();
}
@end

namespace {
TexpressoSparkleDelegate *delegate;
SPUStandardUpdaterController *controller;
}

bool TexpressoSparkle::available()
{
    if (QGuiApplication::platformName() != QStringLiteral("cocoa")) return false;
    NSBundle *bundle = NSBundle.mainBundle;
    return [bundle objectForInfoDictionaryKey:@"SUFeedURL"] != nil
        && [bundle objectForInfoDictionaryKey:@"SUPublicEDKey"] != nil;
}

void TexpressoSparkle::configure(bool automaticChecks, int intervalDays, UpdateChecker *owner)
{
    const bool starting = controller == nil;
    if (starting) {
        delegate = [[TexpressoSparkleDelegate alloc] init];
        delegate->owner = owner;
        controller = [[SPUStandardUpdaterController alloc] initWithStartingUpdater:NO
            updaterDelegate:delegate userDriverDelegate:nil];
    }
    SPUUpdater *updater = controller.updater;
    const NSTimeInterval interval = qMax(intervalDays, 1) * 86400.0;
    if (updater.updateCheckInterval != interval) updater.updateCheckInterval = interval;
    if (updater.automaticallyChecksForUpdates != automaticChecks)
        updater.automaticallyChecksForUpdates = automaticChecks;
    if (starting) [controller startUpdater];
}

void TexpressoSparkle::check()
{
    [controller checkForUpdates:nil];
}

QDateTime TexpressoSparkle::lastCheck()
{
    NSDate *last = controller.updater.lastUpdateCheckDate;
    return last ? QDateTime::fromMSecsSinceEpoch(qRound64(last.timeIntervalSince1970 * 1000)) : QDateTime();
}
