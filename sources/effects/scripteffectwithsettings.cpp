#include "scripteffectwithsettings.h"

#include "../widgets/scripteffectsettings.h"
#include "../widgets/PythonConsoleWidget.h"

#include "../ScriptModel.h"

#include <QSettings>

const char PREFIX[] = "/ScriptEffectSettings/";

ScriptEffectWithSettings::ScriptEffectWithSettings(ScriptModel* scriptModel, const FunctionInfo& functionInfo, QObject* parent)
    : EffectWithSettings(parent), mScriptModel(scriptModel), mFunctionInfo(functionInfo) 
{
}

AbstractEffectSettings* ScriptEffectWithSettings::getSettingsWidget()
{
    auto effectSettings = QSettings().value(PREFIX + mFunctionInfo.name).toList();
    return new ScriptEffectSettings(mFunctionInfo, effectSettings);
}

QWidget* ScriptEffectWithSettings::getConsoleWidget()
{
    auto res = new PythonConsoleWidget();
    connect(mScriptModel, &ScriptModel::appendPythonOutput, res, &PythonConsoleWidget::appendPythonOutput);
    return res;
}

void ScriptEffectWithSettings::convertImage(const QRect& selection, const QImage* source, const QImage* markup, QImage& image, const QVariantList& matrix, std::weak_ptr<EffectRunCallback> callback)
{
    QVariantList args;
    if (mFunctionInfo.selectionAware())
    {
        args << selection;
    }
    if (source)
    {
        args << *source;
    }
    if (markup && mFunctionInfo.usesMarkup())
    {
        args << *markup;
    }
    args << matrix;
    
    QVariant result = mScriptModel->call(mFunctionInfo.name, args, callback);
    image = result.value<QImage>();

    QSettings().setValue(PREFIX + mFunctionInfo.name, matrix);
}
