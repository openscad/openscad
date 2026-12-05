#pragma once

#include <QAction>
#include <QDockWidget>
#include <QString>

class Dock : public QDockWidget
{
  Q_OBJECT

public:
  Dock(QWidget *parent = nullptr);
  virtual ~Dock();

  void setName(const QString& name_);
  [[nodiscard]] QString getName() const;

  QAction *getToggleAction();
  QAction *getNavigationAction();

  void setNameSuffix(const QString& namesuffix_);
  void setTitleBarVisibility(bool isVisible);
  void updateTitle();

public slots:
  void onTopLevelStatusChanged(bool);

private:
  QString getBaseName(const QString& title) const;

  QString name;
  QString namesuffix;
  QAction *dockNavigationAction;
  QAction *dockToggleAction;
  QWidget *dockTitleWidget;
};
