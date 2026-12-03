#pragma once

#include <QString>

bool usesBuiltinPluginWindow(const QString &id, const QString &version);
int runBuiltinPlugin(const QString &id, bool dark, const QString &dataDir = {}, bool qinglan = false);
