#pragma once

#include <QAction>
#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QIODevice>
#include <QIcon>
#include <QLabel>
#include <QList>
#include <QMainWindow>
#include <QMap>
#include <QMutex>
#include <QObject>
#include <QPoint>
#include <QShortcut>
#include <QSignalMapper>
#include <QSoundEffect>
#include <QString>
#include <QStringList>
#include <QTime>
#include <QTimer>
#include <QUrl>
#include <QWidget>
#include <ctime>
#include <memory>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/Context.h"
#include "core/SourceFile.h"
#include "glview/Camera.h"
#include "glview/Renderer.h"
#ifdef STATIC_QT_SVG_PLUGIN
#include <QtPlugin>
Q_IMPORT_PLUGIN(QSvgPlugin)
#endif

class BuiltinContext;
class GeometryWorker;
class CSGNode;
class CSGProducts;
class FontListDialog;
class LibraryInfoDialog;
class Preferences;
class ProgressWidget;
class ThrownTogetherRenderer;
class AIDock;

#include "RenderStatistic.h"
#include "core/Tree.h"
#include "core/customizer/ParameterSet.h"
#include "geometry/Geometry.h"
#include "gui/Editor.h"
#include "gui/Measurement.h"
#include "gui/RubberBandManager.h"
#include "gui/TabManager.h"
#include "gui/UIUtils.h"
#include "gui/input/InputDriverEvent.h"
#include "gui/qt-obsolete.h"  // IWYU pragma: keep
#include "gui/qtgettext.h"    // IWYU pragma: keep
#include "io/export.h"
#include "io/export_enums.h"
#include "ui_MainWindow.h"
#include "utils/printutils.h"
#include "utils/scope_guard.hpp"

class UXTest;
class MainWindow : public QMainWindow, public Ui::MainWindow, public InputEventHandler
{
  Q_OBJECT

  friend UXTest;

public:
  Preferences *prefs;

  QTimer *consoleUpdater;

  bool isPreview;

  QTimer *autoReloadTimer;
  QTimer *waitAfterReloadTimer;
  RenderStatistic renderStatistic;

  std::shared_ptr<SourceFile> rootFile;            // Result of parsing
  std::shared_ptr<SourceFile> parsedFile;          // Last parse for include list
  std::shared_ptr<AbstractNode> absoluteRootNode;  // Result of tree evaluation
  std::shared_ptr<AbstractNode> rootNode;          // Root if the root modifier (!) is used
#ifdef ENABLE_PYTHON
  bool python_active;
  std::string trusted_edit_document_name;
  std::string untrusted_edit_document_name;
  bool trust_python_file(const std::string& file, const std::string& content);
#endif
  Tree tree;
  EditorInterface *activeEditor = nullptr;
  TabManager *tabManager;
  AIDock *aiDock;

  std::shared_ptr<const Geometry> rootGeom;
  std::shared_ptr<Renderer> geomRenderer;
#ifdef ENABLE_OPENCSG
  std::shared_ptr<Renderer> previewRenderer;
#endif
  std::shared_ptr<Renderer> thrownTogetherRenderer;

  QString lastCompiledDoc;

  std::vector<QAction *> fileActionRecentFiles;
  QShortcut *shortcutNextWindow{nullptr};
  QShortcut *shortcutPreviousWindow{nullptr};

  Measurement::Measurement meas;

  int compileErrors = 0;
  int compileWarnings = 0;

  MainWindow(const QStringList& filenames);
  ~MainWindow() override;

private:
  QLabel versionLabel;
  QLabel backend3DLabel;

  RubberBandManager rubberBandManager;

  std::vector<std::pair<Dock *, QString>> docks;

  volatile bool isClosing = false;
  void saveWindowState();
  // Saves the window layout shortly after it changes, so it survives an exit
  // that skips closeEvent() (crash, kill, OS shutdown).
  QTimer *windowStateSaveTimer = nullptr;
  bool windowStateRestored = false;
  void scheduleWindowStateSave();
  void saveWindowStateIfIdle();
  void consoleOutputRaw(const QString& msg);
  void clearAllSelectionIndicators();
  void setSelectionIndicatorStatus(EditorInterface *editor, int nodeIndex,
                                   EditorSelectionIndicatorStatus status);

  void setupWindow();
  void setupCoreSubsystems();
  void setupStatusBar();
  void setupConsole();
  void setupErrorLog();
  void setupEditor(const QStringList& filenames);
  void setupCustomizer();
  void setupAnimate();
  void setupFontList();
  void setupColorList();
  void setupViewportControl();
  void setupPreferences();
  void setup3DView();
  void setupInput();
  void setupDocks();
  void setupMenusAndActions();
  void restoreWindowState();
  void restoreToolBarVisibility();
  void openRemainingFiles(const QStringList& filenames);
  void setupAIDock();

protected:
  void closeEvent(QCloseEvent *event) override;
  void moveEvent(QMoveEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;
  void changeEvent(QEvent *event) override;

private slots:
  void updateUndockMode(bool undockMode);
  void updateReorderMode(bool reorderMode);
  void setFont(const QString& family, uint size);
  void setColorScheme(const QString& cs);
  void showProgress();
  void openCSGSettingsChanged();
  void consoleOutput(const Message& msgObj);
  void setSelection(int index);
  void updateBackend3DLabel();

  // implements the actions to be done when the selection menu is closing
  // the seclection menu is the one that show up when right click on the geometry in the 3d view.
  void onHoveredObjectInSelectionMenu();

  void measureFinished();
  void errorLogOutput(const Message& log_msg);
  void onNavigationOpenContextMenu();
  void onNavigationCloseContextMenu();
  void onNavigationHoveredContextMenuEntry();
  void onNavigationTriggerContextMenuEntry();
  void setAllMouseViewActions();

  // implement the different actions needed when
  // the tab manager editor is changed.
  void onTabManagerEditorChanged(EditorInterface *);

  // implement the different actions needed when
  // the tab manager editor is about to close one of the tab
  void onTabManagerAboutToCloseEditor(EditorInterface *);

  // implement the different actions needed when an editor
  // has its content replaced (because of load)
  void onTabManagerEditorContentReloaded(EditorInterface *reloadedEditor);

public:
  static void consoleOutput(const Message& msgObj, void *userdata);
  static void errorLogOutput(const Message& log_msg, void *userdata);
  static void noOutputConsole(const Message&, void *) {}   // /dev/null
  static void noOutputErrorLog(const Message&, void *) {}  // /dev/null

  bool fileChangedOnDisk();

  // Parse the document contained in the editor, update the editors's parameters and returns a SourceFile
  // object if parsing suceeded. Nullptr otherwise.
  std::shared_ptr<SourceFile> parseDocument(EditorInterface *editor);

  void parseTopLevelDocument();
  void exceptionCleanup();
  void setLastFocus(QWidget *widget);
  void UnknownExceptionCleanup(std::string msg = "");
  void showFind(bool doFindAndReplace);

private:
  [[nodiscard]] QString getCurrentFileName() const;

  void setRenderVariables(ContextHandle<BuiltinContext>& context);
  void updateCompileResult();
  void compile(bool reload, bool forcedone = false);
  void compileCSG();
  bool checkEditorModified();
  QString dumpCSGTree(const std::shared_ptr<AbstractNode>& root);

  // Opens an independent windows with a text area showing the text given in argument
  // The "type" is used to specify the type of content with the title of the window,
  void showTextInWindow(const QString& type, const QString& textToShow);

  // Change the perspective mode of the 3D view.
  typedef Camera::ProjectionType ProjectionType;
  void setProjectionType(ProjectionType mode);

  void loadViewSettings();
  void loadDesignSettings();
  void prepareCompile(const char *afterCompileSlot, bool procevents, bool preview);
  void saveBackup();
  void writeBackup(QFile *file);
  void show_examples();
  void addKeyboardShortCut(const QList<QAction *>& actions);
  void updateStatusBar(ProgressWidget *progressWidget);
  void activateDock(Dock *);
  Dock *findVisibleDockToActivate(int offset) const;
  Dock *getNextDockFromSender(QObject *sender);
  void addExportActions(QToolBar *toolbar, QAction *action) const;
  QAction *formatIdentifierToAction(const std::string& identifier) const;
  QString getDockBaseName(const QString& title) const;

  LibraryInfoDialog *libraryInfoDialog{nullptr};
  FontListDialog *fontListDialog{nullptr};
  QSignalMapper *exportFormatMapper;

public slots:
  void updateExportActions();
  void updateRecentFiles(const QString& FileSavedOrOpened);
  void updateDockTitles();
  void updateRecentFileActions();
  void handleFileDrop(const QUrl& url);
  void batchExportConfigurations(const std::vector<int>& presetIndices);
  void applyImportedDesignDefaults(EditorInterface *editor);
  void renameParameterInSource(EditorInterface *editor, const QString& oldName,
                               const QString& newName);
  void addParameterToSource(EditorInterface *editor);
  void finishTypedRenames(EditorInterface *editor);
  // With Preferences > Advanced "Save the viewport with the model": copy the camera
  // into the model's .json (written when the model is saved), and apply it when
  // the model is opened. Only for the active editor, whose model the 3D view shows.
  void storeViewportInModel(EditorInterface *editor);
  void restoreViewportFromModel(EditorInterface *editor);
  void editParameterInSource(EditorInterface *editor, const QString& name);
  void deleteParameterFromSource(EditorInterface *editor, const QString& name);
  void applyParameterSourceEdit(EditorInterface *editor, const std::string& text,
                                const std::string& message);

private slots:
  void on_fileActionOpen_triggered();
  void on_fileActionNewWindow_triggered();
  void on_fileActionOpenWindow_triggered();
  void actionOpenRecent();
  void actionOpenExample();
  void on_fileActionClearRecent_triggered();
  void on_fileActionSave_triggered();
  void on_fileActionSaveAs_triggered();
  void on_fileActionPythonRevoke_triggered();
  void on_fileActionPythonCreateVenv_triggered();
  void on_fileActionPythonSelectVenv_triggered();
  void on_fileActionSaveACopy_triggered();
  void on_fileActionReload_triggered();
  void on_fileShowLibraryFolder_triggered();
  void on_editActionConvertTabsToSpaces_triggered();
  void on_editActionCopy_triggered();

  void instantiateRoot();
  void compileDone(bool didchange);
  void compileEnded();
  void resetCompileMessageCounts();
  void selectPreviewViewMode();

private slots:
  void on_editActionCopyVPT_triggered();
  void on_editActionCopyVPR_triggered();
  void on_editActionCopyVPD_triggered();
  void on_editActionCopyVPF_triggered();
  void on_editActionPreferences_triggered();
  void on_viewActionHideEditorToolBar_toggled(bool checked);
  void on_viewActionHide3DViewToolBar_toggled(bool checked);
  void showLink(const QString&);

  // Handle the Next/Prev dock menu action when the is hovered, currently this activate the rubberband
  void onWindowActionNextPrevHovered();

  // Handle the Next/Prev dock menu action when the is validatee, currently switch to the targetted dock
  // and remove the rubberband
  void onWindowActionNextPrevTriggered();

  // Handle the Next/Prev shortcut, currently switch to the targetted dock
  // and adds the rubberband, the rubbreband is removed on shortcut key release.
  void onWindowShortcutNextPrevActivated();
  void onWindowShortcutExport3DActivated();

  void onEditorDockVisibilityChanged(bool isVisible);
  void onConsoleDockVisibilityChanged(bool isVisible);
  void onErrorLogDockVisibilityChanged(bool isVisible);
  void onAnimateDockVisibilityChanged(bool isVisible);
  void onFontListDockVisibilityChanged(bool isVisible);
  void onColorListDockVisibilityChanged(bool isVisible);
  void onViewportControlDockVisibilityChanged(bool isVisible);
  void onParametersDockVisibilityChanged(bool isVisible);

  void onAIDockVisibilityChanged(bool isVisible);
  void onExperimentalChanged();

  void onColorListColorSelected(const QString&);

  void on_editActionInsertTemplate_triggered();
  void on_editActionFoldAll_triggered();

public slots:
  void hideFind();
  void on_editActionFind_triggered();
  void on_editActionFindAndReplace_triggered();

private slots:
  void actionSelectFind(int);
  void findString(const QString&);
  void on_editActionFindNext_triggered();
  void on_editActionFindPrevious_triggered();
  void on_editActionUseSelectionForFind_triggered();
  void replace();
  void replaceAll();

  // Mac OSX FindBuffer support
  void findBufferChanged();
  void updateFindBuffer(const QString&);
  bool event(QEvent *event) override;

protected:
  bool eventFilter(QObject *obj, QEvent *event) override;

public slots:
  void actionRenderPreview();
  void on_designActionPreview_triggered();
private slots:
  void csgRender();
  void csgReloadRender();
  void on_designAction3DPrint_triggered();
  void sendToExternalTool(class ExternalToolInterface& externalToolService);
  void on_designActionRender_triggered();
  void actionRenderDone(const std::shared_ptr<const Geometry>&);
  void cgalRender();
  void handleMeasurementClicked(QAction *clickedAction);
  void on_designCheckValidity_triggered();
  void on_designActionDisplayAST_triggered();
  void on_designActionDisplayCSGTree_triggered();
  void on_designActionDisplayCSGProducts_triggered();
  bool canExport(unsigned int dim);
  void actionExport(unsigned int dim, ExportInfo& exportInfo);
  void actionExportFileFormat(int fmt);
  void on_editActionCopyViewport_triggered();
  void on_designActionFlushCaches_triggered();

public:
  void viewModeActionsUncheck();
  void setCurrentOutput();
  void clearCurrentOutput();
  void hideCurrentOutput();
  auto scopedSetCurrentOutput()
  {
    setCurrentOutput();
    return sg::make_scope_guard([this] { clearCurrentOutput(); });
  }
  bool isEmpty();

  void onAxisChanged(InputEventAxisChanged *event) override;
  void onButtonChanged(InputEventButtonChanged *event) override;

  void onTranslateEvent(InputEventTranslate *event) override;
  void onRotateEvent(InputEventRotate *event) override;
  void onRotate2Event(InputEventRotate2 *event) override;
  void onActionEvent(InputEventAction *event) override;
  void onZoomEvent(InputEventZoom *event) override;

  QList<double> getTranslation() const;
  QList<double> getRotation() const;
  std::unordered_map<FileFormat, QAction *> exportMap;

public slots:
  void actionReloadRenderPreview();
  void on_designActionReloadAndPreview_triggered();
  void on_toolButtonCompileResultClose_clicked();
  void processEvents();
  void jumpToLine(int, int);
  void openFileFromPath(const QString&, int);

  void viewModeRender();
#ifdef ENABLE_OPENCSG
  void viewModePreview();
  void on_viewActionPreview_triggered();
#endif
  void viewModeThrownTogether();
  void on_viewActionThrownTogether_triggered();
  void updateViewModeAfterGLInit();
  void on_viewActionShowEdges_toggled(bool checked);
  void on_viewActionShowAxes_toggled(bool checked);
  void on_viewActionShowScaleProportional_toggled(bool checked);
  void on_viewActionShowCrosshairs_toggled(bool checked);
  void on_viewActionTop_triggered();
  void on_viewActionBottom_triggered();
  void on_viewActionLeft_triggered();
  void on_viewActionRight_triggered();
  void on_viewActionFront_triggered();
  void on_viewActionBack_triggered();
  void on_viewActionDiagonal_triggered();
  void on_viewActionCenter_triggered();
  void on_viewActionPerspective_toggled(bool checked);
  void on_viewActionOrthogonal_toggled(bool checked);
  void viewTogglePerspective();
  void on_viewActionResetView_triggered();
  void on_viewActionViewAll_triggered();
  void editorContentChanged();
  void leftClick(QPoint coordinate);
  void rightClick(QPoint coordinate);
  void dragEnterEvent(QDragEnterEvent *event) override;
  void dropEvent(QDropEvent *event) override;
  void on_helpActionAbout_triggered();
  void on_helpActionHomepage_triggered();
  void on_helpActionManual_triggered();
  void on_helpActionOfflineManual_triggered();
  void on_helpActionCheatSheet_triggered();
  void on_helpActionOfflineCheatSheet_triggered();
  void on_helpActionLibraryInfo_triggered();
  void checkAutoReload();
  void waitAfterReload();
  void on_designActionAutoReload_toggled(bool);

private:
  bool network_progress_func(const double permille);
  bool batchExportConfiguration(const std::string& fulltext, const std::string& fname,
                                const ParameterSet& configuration, const ExportInfo& exportInfo,
                                const std::string& outputPath);
  static void report_func(const std::shared_ptr<const AbstractNode>&, void *vp, int mark);
  static bool undockMode;
  static bool reorderMode;
  static const int tabStopWidth;
  static QElapsedTimer *progressThrottle;
  QWidget *lastFocus;  // keep track of active copyable widget (Editor|Console) for global menu action
                       // Edit->Copy

  std::shared_ptr<CSGNode> csgRoot;         // Result of the CSGTreeEvaluator
  std::shared_ptr<CSGNode> normalizedRoot;  // Normalized CSG tree
  std::shared_ptr<CSGProducts> rootProduct;
  std::shared_ptr<CSGProducts> highlightsProducts;
  std::shared_ptr<CSGProducts> backgroundProducts;
  int currentlySelectedObject{-1};

  char const *afterCompileSlot;
  bool procevents{false};
  ProgressWidget *progresswidget{nullptr};
  GeometryWorker *geometryWorker;
  QMutex consolemutex;
  EditorInterface *renderedEditor;  // stores pointer to editor which has been most recently rendered
  time_t includesMTime{0};          // latest include mod time
  time_t depsMTime{0};              // latest dependency mod time
  std::unordered_map<QString, QString> exportPaths;  // for each file type, where it was exported to last
  // look up the last export path and generate one if not found
  QString exportPath(const QString& suffix, const QString& basename = "");
  // The editor whose content the last render (F6), and so rootGeom, came from
  EditorInterface *rootGeomEditor = nullptr;
  int lastParserErrorPos{-1};  // last highlighted error position
  int tabCount = 0;
  ExportPdfPaperSize sizeString2Enum(const QString& current);
  ExportPdfPaperOrientation orientationsString2Enum(const QString& current);

  QMenu *navigationMenu{nullptr};
  QSoundEffect *renderCompleteSoundEffect;

  void resetMeasurementsState(bool enable, const QString& tooltipMessage);
  QActionGroup *measurementGroup;
  QAction *activeMeasurement = nullptr;

  QActionGroup *viewActionProjectionGroup;
  QActionGroup *previewModeGroup;

signals:
  void highlightError(int);
  void unhighlightLastError();

#ifdef ENABLE_GUI_TESTS
public:
  std::shared_ptr<AbstractNode> instantiateRootFromSource(SourceFile *file);
signals:
  // This is a new signal introduced while drafting the testing framework, while in experimental mode
  // we protected it using the #ifdef/endif so it should not be considered as part of the MainWindow API.
  void compilationDone(SourceFile *);
#endif  //
};

class GuiLocker
{
public:
  GuiLocker() { GuiLocker::lock(); }
  ~GuiLocker() { GuiLocker::unlock(); }
  static bool isLocked() { return guiLocked > 0; }
  static void lock() { guiLocked++; }
  static void unlock() { guiLocked--; }

private:
  static unsigned int guiLocked;
};
