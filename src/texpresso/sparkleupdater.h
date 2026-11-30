#ifndef TEXSTUDIO_SPARKLE_UPDATER_H
#define TEXSTUDIO_SPARKLE_UPDATER_H

#include <QDateTime>

class UpdateChecker;

namespace TexpressoSparkle {
bool available();
void configure(bool automaticChecks, int intervalDays, UpdateChecker *owner);
void check();
QDateTime lastCheck();
}

#endif
