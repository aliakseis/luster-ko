#pragma once

#include "effectwithsettings.h"
#include "../ScriptInfo.h"

class ScriptModel;

class ScriptEffectWithSettings : public EffectWithSettings
{
public:
    ScriptEffectWithSettings(ScriptModel* scriptModel, const FunctionInfo& functionInfo, QObject* parent = 0);

private:
    ScriptModel* mScriptModel;
    FunctionInfo mFunctionInfo;

    // Inherited via EffectWithSettings
    AbstractEffectSettings* getSettingsWidget() override;
    QWidget* getConsoleWidget() override;
    void convertImage(const QRect& selection, const QImage* source, const QImage* markup, QImage& image, const QVariantList& matrix, std::weak_ptr<EffectRunCallback> callback = {}) override;
};
