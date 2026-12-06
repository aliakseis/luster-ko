/*
 * This source file is part of luster-ko.
 *
 * Copyright (c) 2026 luster-ko <https://github.com/aliakseis/luster-ko>
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
 * CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
 * SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */

#include "mainwindow.h"
#include "widgets/toolbar.h"
#include "imagearea.h"
#include "datasingleton.h"
#include "dialogs/settingsdialog.h"
#include "widgets/palettebar.h"
#include "set_dark_theme.h"
#include "ScriptModel.h"

#include <QApplication>
#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QStatusBar>
#include <QMessageBox>
#include <QScrollArea>
#include <QLabel>
#include <QtEvents>
#include <QPainter>
#include <QInputDialog>
#include <QUndoGroup>
#include <QtCore/QTimer>
#include <QtCore/QMap>
#include <QSettings>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QFontDatabase>
#include <QSlider>
#include <QMimeData>

#undef slots

#include <Python.h>

namespace {

QString strippedName(const QString& fullFileName)
{
    return QFileInfo(fullFileName).fileName();
}

QString elideStatusText(const QString& text, int maxLen = 120)
{
    if (text.size() <= maxLen)
        return text;

    QString tail = text.right(maxLen - 3);

    int spacePos = tail.indexOf(' ');
    if (spacePos > 0 && spacePos < 20) // avoid ugly mid-word cut
        tail = tail.mid(spacePos + 1);

    return "..." + tail;
}

double sliderToScale(int slider)
{
    // slider 0..1000 -> exponent -3..+3
    double x = (slider / 1000.0) * 6.0 - 3.0;
    return std::exp2(x);   // 2^x
}

int scaleToSlider(double scale)
{
    double x = std::log2(scale);        // exponent
    double slider = (x + 3.0) / 6.0 * 1000.0;
    return int(std::clamp(slider, 0.0, 1000.0));
}

} // namespace

MainWindow::MainWindow(QStringList filePaths, QWidget *parent)
    : QMainWindow(parent), mPrevInstrumentSet(false)
{
    QSize winSize = DataSingleton::Instance()->getWindowSize();
    if (DataSingleton::Instance()->getIsRestoreWindowSize() &&  winSize.isValid()) {
        resize(winSize);
    }

    setWindowIcon(QIcon(":/media/logo/l_64.png"));

    mUndoStackGroup = new QUndoGroup(this);

    initializeMainMenu();
    initializeToolBars();

    // Connect markup mode button and action
    connect(mToolbar->mMarkupButton, &QToolButton::toggled, this, &MainWindow::onMarkupMode);
    connect(mToolbar->mMarkupButton, &QToolButton::toggled, mMarkupModeAction, &QAction::setChecked);
    connect(mMarkupModeAction, &QAction::toggled, mToolbar->mMarkupButton, &QToolButton::setChecked);
    connect(mToolbar, &ToolBar::markupTransparencyChanged,
            this, &MainWindow::onMarkupTransparencyChanged);

    initializeStatusBar();
    initializeTabWidget();

    scaleSlider = new QSlider(Qt::Horizontal, this);
    scaleSlider->setRange(0, 1000);
    scaleSlider->setValue(500);   // 1.0x zoom midpoint
    scaleSlider->setSingleStep(1);
    scaleSlider->setPageStep(10);

    // Put slider on the RIGHT side of the status bar
    statusBar()->addPermanentWidget(scaleSlider);
    connect(scaleSlider, &QSlider::valueChanged, this, [this](int value) {
        if (auto area = getCurrentImageArea()) {
            area->setZoom(sliderToScale(value));
        }
    });

    if(filePaths.isEmpty())
    {
        initializeNewTab();
    }
    else
    {
        for(const auto& path : filePaths)
        {
            initializeNewTab(true, false, path);
        }
    }
    qRegisterMetaType<InstrumentsEnum>("InstrumentsEnum");

    if (DataSingleton::Instance()->getIsLoadScript())
    {
        auto oldFont = mStatusLabel->font();
        QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        f.setStyleHint(QFont::Monospace);
        f.setFixedPitch(true);
        mStatusLabel->setFont(f);

        m_lastNonEmptyLine = tr("Loading script...");
        mStatusLabel->setText(m_lastNonEmptyLine);
        mScriptModel = new ScriptModel(this, DataSingleton::Instance()->getVirtualEnvPath());
        connect(mScriptModel, &ScriptModel::appendPythonOutput, this, &MainWindow::processConsoleText);
        auto future = QtConcurrent::run([this, path = DataSingleton::Instance()->getScriptPath()] {
            mScriptModel->LoadScript(path);
        });
        auto* watcher = new QFutureWatcher<void>(this);
        connect(watcher, &QFutureWatcher<void>::finished, this, [this, oldFont] {
            disconnect(mScriptModel, &ScriptModel::appendPythonOutput, this, &MainWindow::processConsoleText);
            mScriptModel->setupActions(mFileMenu, mEffectsMenu, mEffectsActMap);
            mStatusLabel->setFont(oldFont);
            mStatusLabel->setText(tr("Ready"));
        });
        watcher->setFuture(future);
    }

    setAcceptDrops(true);
}

MainWindow::~MainWindow()
{
}

void MainWindow::initializeTabWidget()
{
    mTabWidget = new QTabWidget();
    mTabWidget->setUsesScrollButtons(true);
    mTabWidget->setTabsClosable(true);
    mTabWidget->setMovable(true);
    connect(mTabWidget, SIGNAL(currentChanged(int)), this, SLOT(activateTab(int)));
    connect(mTabWidget, SIGNAL(currentChanged(int)), this, SLOT(enableActions(int)));
    connect(mTabWidget, SIGNAL(tabCloseRequested(int)), this, SLOT(closeTab(int)));
    setCentralWidget(mTabWidget);
}

ImageArea* MainWindow::initializeNewTab(bool openFile, bool askCanvasSize, const QString &filePath)
{
    ImageArea *imageArea;
    QString fileName(tr("Untitled Image"));
    if(openFile)
    {
        imageArea = new ImageArea(openFile, false, filePath, this);
        fileName = imageArea->getFileName();
    }
    else
    {
        imageArea = new ImageArea(false, askCanvasSize, {}, this);
    }

    if (imageArea->getFileName().isNull())
    {
        delete imageArea;
        return nullptr;
    }

    QScrollArea *scrollArea = new QScrollArea();
    scrollArea->setAttribute(Qt::WA_DeleteOnClose);
    scrollArea->setBackgroundRole(QPalette::Dark);
    scrollArea->setWidget(imageArea);

    mTabWidget->addTab(scrollArea, fileName);
    mTabWidget->setCurrentIndex(mTabWidget->count()-1);

    mUndoStackGroup->addStack(imageArea->getUndoStack());
    connect(imageArea, SIGNAL(sendPrimaryColorView()), mToolbar, SLOT(setPrimaryColorView()));
    connect(imageArea, SIGNAL(sendSecondaryColorView()), mToolbar, SLOT(setSecondaryColorView()));
    connect(imageArea, SIGNAL(sendRestorePreviousInstrument()), this, SLOT(restorePreviousInstrument()));
    connect(imageArea, SIGNAL(sendSetInstrument(InstrumentsEnum)), this, SLOT(setInstrument(InstrumentsEnum)));
    connect(imageArea, SIGNAL(sendNewImageSize(QSize)), this, SLOT(setNewSizeToSizeLabel(QSize)));
    connect(imageArea, SIGNAL(sendCursorPos(QPoint)), this, SLOT(setNewPosToPosLabel(QPoint)));
    connect(imageArea, SIGNAL(sendColor(QColor)), this, SLOT(setCurrentPipetteColor(QColor)));
    connect(imageArea, SIGNAL(sendEnableCopyCutActions(bool)), this, SLOT(enableCopyCutActions(bool)));
    connect(imageArea, SIGNAL(sendEnableSelectionInstrument(bool)), this, SLOT(instumentsAct(bool)));
    connect(imageArea, &ImageArea::zoomChanged, this, [this]() {
        if (auto area = getCurrentImageArea()) {
            double zoom = area->getZoomFactor();
            scaleSlider->blockSignals(true);
            scaleSlider->setValue(scaleToSlider(zoom));
            scaleSlider->blockSignals(false);
        }
        });

    setWindowTitle(QString("%1 - luster-ko").arg(fileName));
    setCurrentFile(imageArea->getFilePath());
    
    return imageArea;
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    for (const QUrl& url : urls) {
        QString filePath = url.toLocalFile();
        qDebug() << "Dropped file:" << filePath;
        initializeNewTab(true, false, filePath);
    }
}

void MainWindow::initializeMainMenu()
{
    mFileMenu = menuBar()->addMenu(tr("&File"));

    mNewAction = new QAction(tr("&New"), this);
    mNewAction->setIcon(QIcon::fromTheme("document-new", QIcon(":/media/actions-icons/document-new.png")));
    mNewAction->setIconVisibleInMenu(true);
    connect(mNewAction, SIGNAL(triggered()), this, SLOT(newAct()));
    mFileMenu->addAction(mNewAction);

    mOpenAction = new QAction(tr("&Open"), this);
    mOpenAction->setIcon(QIcon::fromTheme("document-open", QIcon(":/media/actions-icons/document-open.png")));
    mOpenAction->setIconVisibleInMenu(true);
    connect(mOpenAction, SIGNAL(triggered()), this, SLOT(openAct()));
    mFileMenu->addAction(mOpenAction);

    mSaveAction = new QAction(tr("&Save"), this);
    mSaveAction->setIcon(QIcon::fromTheme("document-save", QIcon(":/media/actions-icons/document-save.png")));
    mSaveAction->setIconVisibleInMenu(true);
    connect(mSaveAction, SIGNAL(triggered()), this, SLOT(saveAct()));
    mFileMenu->addAction(mSaveAction);

    mSaveAsAction = new QAction(tr("Save as..."), this);
    mSaveAsAction->setIcon(QIcon::fromTheme("document-save-as", QIcon(":/media/actions-icons/document-save-as.png")));
    mSaveAsAction->setIconVisibleInMenu(true);
    connect(mSaveAsAction, SIGNAL(triggered()), this, SLOT(saveAsAct()));
    mFileMenu->addAction(mSaveAsAction);

    mCloseAction = new QAction(tr("&Close"), this);
    mCloseAction->setIcon(QIcon::fromTheme("window-close", QIcon(":/media/actions-icons/window-close.png")));
    mCloseAction->setIconVisibleInMenu(true);
    connect(mCloseAction, SIGNAL(triggered()), this, SLOT(closeTabAct()));
    mFileMenu->addAction(mCloseAction);

    for (int i = 0; i < MaxRecentFiles; ++i) {
        recentFileActs[i] = new QAction(this);
        recentFileActs[i]->setVisible(false);
        connect(recentFileActs[i], SIGNAL(triggered()),
            this, SLOT(openRecentFile()));
    }

    mRecentMenu = mFileMenu->addMenu(tr("Recent Files"));
    for (int i = 0; i < MaxRecentFiles; ++i)
        mRecentMenu->addAction(recentFileActs[i]);

    updateRecentFileActions();

    mFileMenu->addSeparator();

    mPrintAction = new QAction(tr("&Print"), this);
    mPrintAction->setIcon(QIcon::fromTheme("document-print", QIcon(":/media/actions-icons/document-print.png")));
    mPrintAction->setIconVisibleInMenu(true);
    connect(mPrintAction, SIGNAL(triggered()), this, SLOT(printAct()));
    mFileMenu->addAction(mPrintAction);

    mFileMenu->addSeparator();

    mExitAction = new QAction(tr("&Exit"), this);
    mExitAction->setIcon(QIcon::fromTheme("application-exit", QIcon(":/media/actions-icons/application-exit.png")));
    mExitAction->setIconVisibleInMenu(true);
    connect(mExitAction, SIGNAL(triggered()), SLOT(close()));
    mFileMenu->addAction(mExitAction);

    QMenu *editMenu = menuBar()->addMenu(tr("&Edit"));

    mUndoAction = mUndoStackGroup->createUndoAction(this, tr("&Undo"));
    mUndoAction->setIcon(QIcon::fromTheme("edit-undo", QIcon(":/media/actions-icons/edit-undo.png")));
    mUndoAction->setIconVisibleInMenu(true);
    mUndoAction->setEnabled(false);
    editMenu->addAction(mUndoAction);

    mRedoAction = mUndoStackGroup->createRedoAction(this, tr("&Redo"));
    mRedoAction->setIcon(QIcon::fromTheme("edit-redo", QIcon(":/media/actions-icons/edit-redo.png")));
    mRedoAction->setIconVisibleInMenu(true);
    mRedoAction->setEnabled(false);
    editMenu->addAction(mRedoAction);

    editMenu->addSeparator();

    mCopyAction = new QAction(tr("&Copy"), this);
    mCopyAction->setIcon(QIcon::fromTheme("edit-copy", QIcon(":/media/actions-icons/edit-copy.png")));
    mCopyAction->setIconVisibleInMenu(true);
    mCopyAction->setEnabled(false);
    connect(mCopyAction, SIGNAL(triggered()), this, SLOT(copyAct()));
    editMenu->addAction(mCopyAction);

    mPasteAction = new QAction(tr("&Paste"), this);
    mPasteAction->setIcon(QIcon::fromTheme("edit-paste", QIcon(":/media/actions-icons/edit-paste.png")));
    mPasteAction->setIconVisibleInMenu(true);
    connect(mPasteAction, SIGNAL(triggered()), this, SLOT(pasteAct()));
    editMenu->addAction(mPasteAction);

    mCutAction = new QAction(tr("C&ut"), this);
    mCutAction->setIcon(QIcon::fromTheme("edit-cut", QIcon(":/media/actions-icons/edit-cut.png")));
    mCutAction->setIconVisibleInMenu(true);
    mCutAction->setEnabled(false);
    connect(mCutAction, SIGNAL(triggered()), this, SLOT(cutAct()));
    editMenu->addAction(mCutAction);

    editMenu->addSeparator();

    QAction *settingsAction = new QAction(tr("&Settings"), this);
    settingsAction->setShortcut(QKeySequence::Preferences);
    settingsAction->setIcon(QIcon::fromTheme("document-properties", QIcon(":/media/actions-icons/document-properties.png")));
    settingsAction->setIconVisibleInMenu(true);
    connect(settingsAction, SIGNAL(triggered()), this, SLOT(settingsAct()));
    editMenu->addAction(settingsAction);

    mInstrumentsMenu = menuBar()->addMenu(tr("&Instruments"));

    auto createAction = [this](const QString& name, const QString& iconPath, InstrumentsEnum key) {
        QAction* action = new QAction(name, this);
        action->setCheckable(true);
        action->setIcon(QIcon(iconPath));
        connect(action, SIGNAL(triggered(bool)), this, SLOT(instumentsAct(bool)));
        mInstrumentsMenu->addAction(action);
        mInstrumentsActMap.insert(key, action);
        };

    createAction(tr("Selection"), ":/media/instruments-icons/cursor.png", CURSOR);
    createAction(tr("Eraser"), ":/media/instruments-icons/lastic.png", ERASER);
    createAction(tr("Color picker"), ":/media/instruments-icons/pipette.png", COLORPICKER);
    createAction(tr("Magnifier"), ":/media/instruments-icons/loupe.png", MAGNIFIER);
    createAction(tr("Pen"), ":/media/instruments-icons/pencil.png", PEN);
    createAction(tr("Line"), ":/media/instruments-icons/line.png", LINE);
    createAction(tr("Spray"), ":/media/instruments-icons/spray.png", SPRAY);
    createAction(tr("Fill"), ":/media/instruments-icons/fill.png", FILL);
    createAction(tr("Rectangle"), ":/media/instruments-icons/rectangle.png", RECTANGLE);
    createAction(tr("Ellipse"), ":/media/instruments-icons/ellipse.png", ELLIPSE);
    createAction(tr("Curve"), ":/media/instruments-icons/curve.png", CURVELINE);
    createAction(tr("Text"), ":/media/instruments-icons/text.png", TEXT);
    // TODO: Add new instrument action here

    mInstrumentsMenu->addSeparator();

    {
        QAction* action = new QAction(tr("Transparent primary color"), this);
        connect(action, SIGNAL(triggered()), this, SLOT(onTransparentPrimaryColor()));
        mInstrumentsMenu->addAction(action);
    }
    {
        QAction* action = new QAction(tr("Transparent secondary color"), this);
        connect(action, SIGNAL(triggered()), this, SLOT(onTransparentSecondaryColor()));
        mInstrumentsMenu->addAction(action);
    }
    {
        mMarkupModeAction = new QAction(tr("Markup mode"), this);
        mMarkupModeAction->setCheckable(true);
        connect(mMarkupModeAction, SIGNAL(triggered(bool)), this, SLOT(onMarkupMode(bool)));
        mInstrumentsMenu->addAction(mMarkupModeAction);
    }

    mEffectsMenu = menuBar()->addMenu(tr("E&ffects"));

    // Define a mapping of effect types to their display names
    struct EffectData {
        EffectsEnum type;
        QString name;
    };

    const QList<EffectData> effectsList = {
        {GRAY, tr("Gray")},
        {NEGATIVE, tr("Negative")},
        {BINARIZATION, tr("Binarization")},
        {GAUSSIANBLUR, tr("Gaussian Blur")},
        {GAMMA, tr("Gamma")},
        {SHARPEN, tr("Sharpen")},
        {CUSTOM, tr("Custom")}
    };

    // Iterate through the effects list and create actions dynamically
    for (const EffectData& effect : effectsList) {
        QAction* effectAction = new QAction(effect.name, this);
        connect(effectAction, SIGNAL(triggered()), this, SLOT(effectsAct()));
        mEffectsMenu->addAction(effectAction);
        mEffectsActMap.insert(effect.type, effectAction);
    }
    mToolsMenu = menuBar()->addMenu(tr("&Tools"));

    QAction *resizeImAction = new QAction(tr("Image size..."), this);
    connect(resizeImAction, SIGNAL(triggered()), this, SLOT(resizeImageAct()));
    mToolsMenu->addAction(resizeImAction);

    QAction *resizeCanAction = new QAction(tr("Canvas size..."), this);
    connect(resizeCanAction, SIGNAL(triggered()), this, SLOT(resizeCanvasAct()));
    mToolsMenu->addAction(resizeCanAction);

    QMenu *rotateMenu = new QMenu(tr("Rotate"));

    QAction *rotateLAction = new QAction(tr("Counter-clockwise"), this);
    rotateLAction->setIcon(QIcon::fromTheme("object-rotate-left", QIcon(":/media/actions-icons/object-rotate-left.png")));
    rotateLAction->setIconVisibleInMenu(true);
    connect(rotateLAction, SIGNAL(triggered()), this, SLOT(rotateLeftImageAct()));
    rotateMenu->addAction(rotateLAction);

    QAction *rotateRAction = new QAction(tr("Clockwise"), this);
    rotateRAction->setIcon(QIcon::fromTheme("object-rotate-right", QIcon(":/media/actions-icons/object-rotate-right.png")));
    rotateRAction->setIconVisibleInMenu(true);
    connect(rotateRAction, SIGNAL(triggered()), this, SLOT(rotateRightImageAct()));
    rotateMenu->addAction(rotateRAction);

    mToolsMenu->addMenu(rotateMenu);

    QMenu *zoomMenu = new QMenu(tr("Zoom"));

    mZoomInAction = new QAction(tr("Zoom In"), this);
    mZoomInAction->setIcon(QIcon::fromTheme("zoom-in", QIcon(":/media/actions-icons/zoom-in.png")));
    mZoomInAction->setIconVisibleInMenu(true);
    connect(mZoomInAction, SIGNAL(triggered()), this, SLOT(zoomInAct()));
    zoomMenu->addAction(mZoomInAction);

    mZoomOutAction = new QAction(tr("Zoom Out"), this);
    mZoomOutAction->setIcon(QIcon::fromTheme("zoom-out", QIcon(":/media/actions-icons/zoom-out.png")));
    mZoomOutAction->setIconVisibleInMenu(true);
    connect(mZoomOutAction, SIGNAL(triggered()), this, SLOT(zoomOutAct()));
    zoomMenu->addAction(mZoomOutAction);

    QAction *advancedZoomAction = new QAction(tr("Advanced Zoom..."), this);
    advancedZoomAction->setIconVisibleInMenu(true);
    connect(advancedZoomAction, SIGNAL(triggered()), this, SLOT(advancedZoomAct()));
    zoomMenu->addAction(advancedZoomAction);

    mToolsMenu->addMenu(zoomMenu);

    QMenu *aboutMenu = menuBar()->addMenu(tr("&About"));

    QAction *aboutAction = new QAction(tr("&About luster-ko"), this);
    aboutAction->setShortcut(QKeySequence::HelpContents);
    aboutAction->setIcon(QIcon::fromTheme("help-about", QIcon(":/media/actions-icons/help-about.png")));
    aboutAction->setIconVisibleInMenu(true);
    connect(aboutAction, SIGNAL(triggered()), this, SLOT(helpAct()));
    aboutMenu->addAction(aboutAction);

    QAction *aboutQtAction = new QAction(tr("About Qt"), this);
    connect(aboutQtAction, SIGNAL(triggered()), qApp, SLOT(aboutQt()));
    aboutMenu->addAction(aboutQtAction);

    updateShortcuts();
}

void MainWindow::initializeStatusBar()
{
    mStatusBar = new QStatusBar();
    setStatusBar(mStatusBar);

    mStatusLabel = new QLabel();
    mSizeLabel = new QLabel();
    mPosLabel = new QLabel();
    mColorPreviewLabel = new QLabel();
    mColorRGBLabel = new QLabel();

    mStatusLabel->setText(tr("Ready"));

    mStatusBar->addPermanentWidget(mStatusLabel);
    mStatusBar->addPermanentWidget(mSizeLabel, -1);
    mStatusBar->addPermanentWidget(mPosLabel, 1);
    mStatusBar->addPermanentWidget(mColorPreviewLabel);
    mStatusBar->addPermanentWidget(mColorRGBLabel, -1);
}

void MainWindow::initializeToolBars()
{
    mToolbar = new ToolBar(mInstrumentsActMap, this);
    addToolBar(Qt::LeftToolBarArea, mToolbar);
    connect(mToolbar, SIGNAL(sendClearStatusBarColor()), this, SLOT(clearStatusBarColor()));
    connect(mToolbar, SIGNAL(sendClearImageSelection()), this, SLOT(clearImageSelection()));

    mPaletteBar = new PaletteBar();
    addToolBar(Qt::BottomToolBarArea, mPaletteBar);

    connect(mPaletteBar, &PaletteBar::colorClicked, mToolbar, &ToolBar::setPrimaryColorView);
    connect(mPaletteBar, &PaletteBar::colorClicked, mToolbar, &ToolBar::setSecondaryColorView);
    // markup color update
    connect(mPaletteBar, &PaletteBar::colorClicked, this, [this]() {
        if (auto area = getCurrentImageArea()) {
            area->update();
        }
        }
    );
}

ImageArea* MainWindow::getCurrentImageArea()
{
    if (mTabWidget->currentWidget()) {
        QScrollArea *tempScrollArea = qobject_cast<QScrollArea*>(mTabWidget->currentWidget());
        ImageArea *tempArea = qobject_cast<ImageArea*>(tempScrollArea->widget());
        return tempArea;
    }
    return nullptr;
}

ImageArea* MainWindow::getImageAreaByIndex(int index)
{
    QScrollArea *sa = static_cast<QScrollArea*>(mTabWidget->widget(index));
    ImageArea *ia = static_cast<ImageArea*>(sa->widget());
    return ia;
}

void MainWindow::activateTab(const int &index)
{
    if(index == -1)
        return;
    mTabWidget->setCurrentIndex(index);
    getCurrentImageArea()->clearSelection();
    setNewSizeToSizeLabel(getCurrentImageArea()->getImage()->size());

    setWindowTitle(QStringLiteral("%1 - luster-ko").arg(
        getCurrentImageArea()->getFileName().isEmpty()
            ? tr("Untitled Image")
            : getCurrentImageArea()->getFileName()));
    mUndoStackGroup->setActiveStack(getCurrentImageArea()->getUndoStack());

    if (auto area = getCurrentImageArea()) {
        scaleSlider->blockSignals(true);
        scaleSlider->setValue(scaleToSlider(area->getZoomFactor()));
        scaleSlider->blockSignals(false);
    }
}

void MainWindow::setNewSizeToSizeLabel(const QSize &size)
{
    mSizeLabel->setText(QStringLiteral("%1 x %2").arg(size.width()).arg(size.height()));
}

void MainWindow::setNewPosToPosLabel(const QPoint &pos)
{
    mPosLabel->setText(QStringLiteral("%1,%2").arg(pos.x()).arg(pos.y()));
}

void MainWindow::setCurrentPipetteColor(const QColor &color)
{
    // 1) RGB -> [0, 1]
    float r = color.red() / 255.0f;
    float g = color.green() / 255.0f;
    float b = color.blue() / 255.0f;

    // 2) RGB -> HSL
    float maxc = std::max({ r, g, b });
    float minc = std::min({ r, g, b });
    float L = (maxc + minc) * 0.5f;
    float d = maxc - minc;

    float H = 0.0f;
    float S = 0.0f;

    if (d > 1e-6f) {
        S = d / (1.0f - std::fabs(2.0f * L - 1.0f));
        if (maxc == r) {
            H = std::fmod((g - b) / d, 6.0f);
        }
        else if (maxc == g) {
            H = ((b - r) / d) + 2.0f;
        }
        else {
            H = ((r - g) / d) + 4.0f;
        }
        H *= 60.0f;
        if (H < 0.0f) {
            H += 360.0f;
        }
    }

    mColorRGBLabel->setText(QStringLiteral("RGB: %1, %2, %3 | HSL: %4, %5%, %6%")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(qRound(H))
        .arg(qRound(S * 100.0f))
        .arg(qRound(L * 100.0f)));

    QPixmap statusColorPixmap = QPixmap(10, 10);
    QPainter statusColorPainter;
    statusColorPainter.begin(&statusColorPixmap);
    statusColorPainter.fillRect(0, 0, 15, 15, color);
    statusColorPainter.end();
    mColorPreviewLabel->setPixmap(statusColorPixmap);
}

void MainWindow::clearStatusBarColor()
{
    mColorPreviewLabel->clear();
    mColorRGBLabel->clear();
}

void MainWindow::newAct()
{
    initializeNewTab(false, DataSingleton::Instance()->getIsAskCanvasSize());
}

void MainWindow::openAct()
{
    initializeNewTab(true);
}

void MainWindow::saveAct()
{
    auto oldFilePath = getCurrentImageArea()->getFilePath();
    if (getCurrentImageArea()->save() && oldFilePath != getCurrentImageArea()->getFilePath()) {
        mTabWidget->setTabText(mTabWidget->currentIndex(), getCurrentImageArea()->getFileName().isEmpty() ?
            tr("Untitled Image") : getCurrentImageArea()->getFileName());
        setCurrentFile(getCurrentImageArea()->getFilePath());
    }
}

void MainWindow::saveAsAct()
{
    if (getCurrentImageArea()->saveAs()) {
        mTabWidget->setTabText(mTabWidget->currentIndex(), getCurrentImageArea()->getFileName().isEmpty() ?
            tr("Untitled Image") : getCurrentImageArea()->getFileName());
        setCurrentFile(getCurrentImageArea()->getFilePath());
    }
}

void MainWindow::printAct()
{
    getCurrentImageArea()->print();
}

void MainWindow::settingsAct()
{
    const bool wasDarkMode = DataSingleton::Instance()->getIsDarkMode();
    SettingsDialog settingsDialog(this);
    if(settingsDialog.exec() == QDialog::Accepted)
    {
        settingsDialog.sendSettingsToSingleton();
        DataSingleton::Instance()->writeSettings();
        updateShortcuts();
        if (wasDarkMode != DataSingleton::Instance()->getIsDarkMode())
        {
            ui_utils::setDarkTheme(DataSingleton::Instance()->getIsDarkMode());
        }
    }
}

void MainWindow::copyAct()
{
    if (ImageArea *imageArea = getCurrentImageArea())
        imageArea->copyImage();
}

void MainWindow::pasteAct()
{
    if (ImageArea *imageArea = getCurrentImageArea())
        imageArea->pasteImage();
}

void MainWindow::cutAct()
{
    if (ImageArea *imageArea = getCurrentImageArea())
        imageArea->cutImage();
}

void MainWindow::updateShortcuts()
{
    mNewAction->setShortcut(DataSingleton::Instance()->getFileShortcutByKey("New"));
    mOpenAction->setShortcut(DataSingleton::Instance()->getFileShortcutByKey("Open"));
    mSaveAction->setShortcut(DataSingleton::Instance()->getFileShortcutByKey("Save"));
    mSaveAsAction->setShortcut(DataSingleton::Instance()->getFileShortcutByKey("SaveAs"));
    mCloseAction->setShortcut(DataSingleton::Instance()->getFileShortcutByKey("Close"));
    mPrintAction->setShortcut(DataSingleton::Instance()->getFileShortcutByKey("Print"));
    mExitAction->setShortcut(DataSingleton::Instance()->getFileShortcutByKey("Exit"));

    mUndoAction->setShortcut(DataSingleton::Instance()->getEditShortcutByKey("Undo"));
    mRedoAction->setShortcut(DataSingleton::Instance()->getEditShortcutByKey("Redo"));
    mCopyAction->setShortcut(DataSingleton::Instance()->getEditShortcutByKey("Copy"));
    mPasteAction->setShortcut(DataSingleton::Instance()->getEditShortcutByKey("Paste"));
    mCutAction->setShortcut(DataSingleton::Instance()->getEditShortcutByKey("Cut"));

    mInstrumentsActMap[CURSOR]->setShortcut(DataSingleton::Instance()->getInstrumentShortcutByKey("Cursor"));
    mInstrumentsActMap[ERASER]->setShortcut(DataSingleton::Instance()->getInstrumentShortcutByKey("Lastic"));
    mInstrumentsActMap[COLORPICKER]->setShortcut(DataSingleton::Instance()->getInstrumentShortcutByKey("Pipette"));
    mInstrumentsActMap[MAGNIFIER]->setShortcut(DataSingleton::Instance()->getInstrumentShortcutByKey("Loupe"));
    mInstrumentsActMap[PEN]->setShortcut(DataSingleton::Instance()->getInstrumentShortcutByKey("Pen"));
    mInstrumentsActMap[LINE]->setShortcut(DataSingleton::Instance()->getInstrumentShortcutByKey("Line"));
    mInstrumentsActMap[SPRAY]->setShortcut(DataSingleton::Instance()->getInstrumentShortcutByKey("Spray"));
    mInstrumentsActMap[FILL]->setShortcut(DataSingleton::Instance()->getInstrumentShortcutByKey("Fill"));
    mInstrumentsActMap[RECTANGLE]->setShortcut(DataSingleton::Instance()->getInstrumentShortcutByKey("Rect"));
    mInstrumentsActMap[ELLIPSE]->setShortcut(DataSingleton::Instance()->getInstrumentShortcutByKey("Ellipse"));
    mInstrumentsActMap[CURVELINE]->setShortcut(DataSingleton::Instance()->getInstrumentShortcutByKey("Curve"));
    mInstrumentsActMap[TEXT]->setShortcut(DataSingleton::Instance()->getInstrumentShortcutByKey("Text"));
    // TODO: Add new instruments' shorcuts here

    mZoomInAction->setShortcut(DataSingleton::Instance()->getToolShortcutByKey("ZoomIn"));
    mZoomOutAction->setShortcut(DataSingleton::Instance()->getToolShortcutByKey("ZoomOut"));
}

void MainWindow::effectsAct()
{
    QAction *currentAction = static_cast<QAction*>(sender());
    getCurrentImageArea()->applyEffect(mEffectsActMap.key(currentAction));
}

void MainWindow::resizeImageAct()
{
    getCurrentImageArea()->resizeImage();
}

void MainWindow::resizeCanvasAct()
{
    getCurrentImageArea()->resizeCanvas();
}

void MainWindow::rotateLeftImageAct()
{
    getCurrentImageArea()->rotateImage(false);
}

void MainWindow::rotateRightImageAct()
{
    getCurrentImageArea()->rotateImage(true);
}

void MainWindow::zoomInAct()
{
    getCurrentImageArea()->setZoomFactor(2.0);
}

void MainWindow::zoomOutAct()
{
    getCurrentImageArea()->setZoomFactor(0.5);
}

void MainWindow::advancedZoomAct()
{
    bool ok;
    qreal factor = QInputDialog::getDouble(this, tr("Enter zoom factor"), tr("Zoom factor:"), 2.5, 0, 1000, 5, &ok);
    if (ok)
    {
        getCurrentImageArea()->setZoomFactor(factor);
    }
}

void MainWindow::closeTabAct()
{
    closeTab(mTabWidget->currentIndex());
}

void MainWindow::closeTab(int index)
{
    ImageArea *ia = getImageAreaByIndex(index);
    if(ia->getEdited())
    {
        int ans = QMessageBox::warning(this, tr("Closing Tab..."),
                                       tr("File has been modified.\nDo you want to save changes?"),
                                       QMessageBox::Yes | QMessageBox::Default,
                                       QMessageBox::No, QMessageBox::Cancel | QMessageBox::Escape);
        switch(ans)
        {
        case QMessageBox::Yes:
            if (ia->save())
                break;
            return;
        case QMessageBox::Cancel:
            return;
        }
    }
    mUndoStackGroup->removeStack(ia->getUndoStack()); //for safety
    QWidget *wid = mTabWidget->widget(index);
    mTabWidget->removeTab(index);
    delete wid;
    if (mTabWidget->count() == 0)
    {
        setWindowTitle("Empty - luster-ko");
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if(!isSomethingModified() || closeAllTabs())
    {
        DataSingleton::Instance()->setWindowSize(size());
        DataSingleton::Instance()->writeState();
        event->accept();
    }
    else
        event->ignore();
}

bool MainWindow::isSomethingModified()
{
    for(int i = 0; i < mTabWidget->count(); ++i)
    {
        if(getImageAreaByIndex(i)->getEdited())
            return true;
    }
    return false;
}

bool MainWindow::closeAllTabs()
{

    while(mTabWidget->count() != 0)
    {
        ImageArea *ia = getImageAreaByIndex(0);
        if(ia->getEdited())
        {
            int ans = QMessageBox::warning(this, tr("Closing Tab..."),
                                           tr("File has been modified.\nDo you want to save changes?"),
                                           QMessageBox::Yes | QMessageBox::Default,
                                           QMessageBox::No, QMessageBox::Cancel | QMessageBox::Escape);
            switch(ans)
            {
            case QMessageBox::Yes:
                if (ia->save())
                    break;
                return false;
            case QMessageBox::Cancel:
                return false;
            }
        }
        QWidget *wid = mTabWidget->widget(0);
        mTabWidget->removeTab(0);
        delete wid;
    }
    return true;
}

void MainWindow::setAllInstrumentsUnchecked(QAction *action)
{
    clearImageSelection();
    foreach (QAction *temp, mInstrumentsActMap)
    {
        if(temp != action)
            temp->setChecked(false);
    }
}

void MainWindow::setInstrumentChecked(InstrumentsEnum instrument)
{
    setAllInstrumentsUnchecked(NULL);
    if(instrument == NONE_INSTRUMENT || instrument == INSTRUMENTS_COUNT)
        return;
    mInstrumentsActMap[instrument]->setChecked(true);
}

void MainWindow::instumentsAct(bool state)
{
    QAction *currentAction = static_cast<QAction*>(sender());
    if(state)
    {
        if(currentAction == mInstrumentsActMap[COLORPICKER] && !mPrevInstrumentSet)
        {
            DataSingleton::Instance()->setPreviousInstrument(DataSingleton::Instance()->getInstrument());
            mPrevInstrumentSet = true;
        }
        setAllInstrumentsUnchecked(currentAction);
        currentAction->setChecked(true);
        DataSingleton::Instance()->setInstrument(mInstrumentsActMap.key(currentAction));
        emit sendInstrumentChecked(mInstrumentsActMap.key(currentAction));
    }
    else
    {
        setAllInstrumentsUnchecked(NULL);
        DataSingleton::Instance()->setInstrument(NONE_INSTRUMENT);
        emit sendInstrumentChecked(NONE_INSTRUMENT);
        if(currentAction == mInstrumentsActMap[CURSOR])
            DataSingleton::Instance()->setPreviousInstrument(mInstrumentsActMap.key(currentAction));
    }
}

void MainWindow::onTransparentPrimaryColor()
{
    DataSingleton::Instance()->setPrimaryColor(Qt::transparent);
}

void MainWindow::onTransparentSecondaryColor()
{
    DataSingleton::Instance()->setSecondaryColor(Qt::transparent);
}

void MainWindow::onMarkupMode(bool state)
{
    DataSingleton::Instance()->setMarkupMode(state);
}

void MainWindow::onMarkupTransparencyChanged(int value)
{
    Q_UNUSED(value);

    if (ImageArea* imageArea = getCurrentImageArea())
        imageArea->update();
}

void MainWindow::enableActions(int index)
{
    //if index == -1 it means, that there is no tabs
    bool isEnable = index == -1 ? false : true;

    mToolsMenu->setEnabled(isEnable);
    mEffectsMenu->setEnabled(isEnable);
    mInstrumentsMenu->setEnabled(isEnable);
    mToolbar->setEnabled(isEnable);
    mPaletteBar->setEnabled(isEnable);

    mSaveAction->setEnabled(isEnable);
    mSaveAsAction->setEnabled(isEnable);
    mCloseAction->setEnabled(isEnable);
    mPrintAction->setEnabled(isEnable);

    if(!isEnable)
    {
        setAllInstrumentsUnchecked(NULL);
        DataSingleton::Instance()->setInstrument(NONE_INSTRUMENT);
        emit sendInstrumentChecked(NONE_INSTRUMENT);
    }
}

void MainWindow::enableCopyCutActions(bool enable)
{
    mCopyAction->setEnabled(enable);
    mCutAction->setEnabled(enable);
}

void MainWindow::clearImageSelection()
{
    if (getCurrentImageArea())
    {
        getCurrentImageArea()->clearSelection();
        DataSingleton::Instance()->setPreviousInstrument(NONE_INSTRUMENT);
    }
}

void MainWindow::restorePreviousInstrument()
{
    setInstrumentChecked(DataSingleton::Instance()->getPreviousInstrument());
    DataSingleton::Instance()->setInstrument(DataSingleton::Instance()->getPreviousInstrument());
    emit sendInstrumentChecked(DataSingleton::Instance()->getPreviousInstrument());
    mPrevInstrumentSet = false;
}

void MainWindow::setInstrument(InstrumentsEnum instrument)
{
    setInstrumentChecked(instrument);
    DataSingleton::Instance()->setInstrument(instrument);
    emit sendInstrumentChecked(instrument);
    mPrevInstrumentSet = false;
}

void MainWindow::helpAct()
{
    QMessageBox::about(this, tr("About luster-ko"),
                       QString("<b>luster-ko</b> %1: %2 <br> <br> %3: "
                               "<a href=\"https://github.com/aliakseis/luster-ko/\">https://github.com/aliakseis/luster-ko/</a>"
                               "<br> <br>Copyright (c) luster-ko team"
                               "<br> <br>%4:<ul>"
                               "<li><a href=\"mailto:grin.minsk@gmail.com\">Nikita Grishko</a> (Gr1N)</li>"
                               "<li><a href=\"mailto:faulknercs@yandex.ru\">Artem Stepanyuk</a> (faulknercs)</li>"
                               "<li><a href=\"mailto:denis.klimenko.92@gmail.com\">Denis Klimenko</a> (DenisKlimenko)</li>"
                               "<li><a href=\"mailto:bahdan.siamionau@gmail.com\">Bahdan Siamionau</a> (Bahdan)</li>"
                               "<li>Aliaksei Sanko (aliakseis)</li>"
                               "</ul>"
                               "<a href=\"https://github.com/avaneev/avir/\">AVIR - Image Resizing Algorithm</a>"
                               "<br>Python version " PY_VERSION)
                               //"<br> %5")
                       .arg(tr("version"), QApplication::applicationVersion(), tr("Site"), tr("Authors")));
}

const auto recentFileList = QStringLiteral("recentFileList");

void MainWindow::setCurrentFile(const QString& fileName)
{
    if (fileName.isEmpty())
        return;

    QSettings settings;
    QStringList files = settings.value(recentFileList).toStringList();
    files.removeAll(fileName);
    files.prepend(fileName);
    while (files.size() > MaxRecentFiles)
        files.removeLast();

    settings.setValue(recentFileList, files);

    updateRecentFileActions();
}

void MainWindow::updateRecentFileActions()
{
    QSettings settings;
    QStringList files = settings.value(recentFileList).toStringList();

    // 1) Remove non-existent files
    QStringList cleaned;
    cleaned.reserve(files.size());

    for (const QString& f : qAsConst(files)) {
        if (QFile::exists(f))
            cleaned << f;
    }

    // If anything was removed - update QSettings
    if (cleaned != files)
        settings.setValue(recentFileList, cleaned);

    // 2) Use cleaned list
    int numRecentFiles = qMin(cleaned.size(), (int)MaxRecentFiles);

    for (int i = 0; i < numRecentFiles; ++i) {
        QString text = tr("&%1 %2").arg(i + 1).arg(strippedName(cleaned[i]));
        recentFileActs[i]->setText(text);
        recentFileActs[i]->setData(cleaned[i]);
        recentFileActs[i]->setVisible(true);
    }

    for (int j = numRecentFiles; j < MaxRecentFiles; ++j)
        recentFileActs[j]->setVisible(false);

    mRecentMenu->menuAction()->setVisible(numRecentFiles > 0);
}

void MainWindow::openRecentFile()
{
    if (auto action = qobject_cast<QAction*>(sender()))
        initializeNewTab(true, false, action->data().toString());
}

void MainWindow::processConsoleText(const QString& text)
{
    QString buffer = text;

    while (!buffer.isEmpty()) {

        int rPos = buffer.indexOf('\r');
        int nPos = buffer.indexOf('\n');

        int pos = -1;
        QChar ctrl;

        if (rPos == -1 && nPos == -1) {
            ctrl = QChar();
        }
        else if (rPos == -1 || (nPos != -1 && nPos < rPos)) {
            pos = nPos;
            ctrl = '\n';
        }
        else {
            pos = rPos;
            ctrl = '\r';
        }

        // No control chars left
        if (pos == -1) {
            if (!buffer.isEmpty()) {
                m_lastLine += buffer;

                // update only if meaningful
                if (!m_lastLine.trimmed().isEmpty())
                    m_lastNonEmptyLine = m_lastLine;
            }
            break;
        }

        QString chunk = buffer.left(pos);

        if (!chunk.isEmpty()) {
            m_lastLine += chunk;

            // update only if meaningful
            if (!m_lastLine.trimmed().isEmpty())
                m_lastNonEmptyLine = m_lastLine;
        }

        if (ctrl == '\n') {
            m_lastLine.clear();
            buffer.remove(0, pos + 1);
            continue;
        }

        if (ctrl == '\r') {
            // handle \r\n
            if (pos + 1 < buffer.size() && buffer[pos + 1] == '\n') {
                m_lastLine.clear();
                buffer.remove(0, pos + 2);
                continue;
            }

            // overwrite line
            m_lastLine.clear();
            buffer.remove(0, pos + 1);
            continue;
        }
    }

    // final display logic
    const QString& toShow =
        m_lastLine.trimmed().isEmpty()
        ? m_lastNonEmptyLine
        : m_lastLine;

    mStatusLabel->setText(elideStatusText(toShow));
}
