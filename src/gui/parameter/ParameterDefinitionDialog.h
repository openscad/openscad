/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2009-2014 Clifford Wolf <clifford@clifford.at> and
 *                          Marius Kintel <marius@kintel.net>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  As a special exception, you have permission to link this program
 *  with the CGAL library and distribute executables, as long as you
 *  follow the requirements of the GNU GPL in regard to all of the
 *  software in the executable aside from CGAL.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 */
#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>
#include <functional>
#include <string>

#include "gui/parameter/ParameterSourceRewriter.h"

class QComboBox;
class QPushButton;
class QDoubleSpinBox;
class QCheckBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;

// Dialog for adding a customizer parameter (D1) or editing an existing one (D4).
// Each field maps to customizer comment syntax; see ParameterSourceRewriter.
class ParameterDefinitionDialog : public QDialog
{
  Q_OBJECT

public:
  enum class Mode { Add, Edit };

  // `groups` are the existing customizer groups, offered in the group box.
  ParameterDefinitionDialog(Mode mode, const ParameterSourceRewriter::ParameterDefinition& initial,
                            const QStringList& groups, QWidget *parent = nullptr);

  ParameterSourceRewriter::ParameterDefinition definition() const;

  // Text shown above the buttons (e.g. a warning about a type change). Empty hides it.
  void setNote(const QString& note);

  // Final check run when OK is pressed, e.g. trying the edit on the current source.
  // Returns an error message, or an empty string if the definition can be applied.
  // The dialog stays open while there is an error.
  using Validator = std::function<std::string(const ParameterSourceRewriter::ParameterDefinition&)>;
  void setValidator(Validator validator) { validator_ = std::move(validator); }

public slots:
  void accept() override;

private slots:
  void updateFieldVisibility();
  // OK is enabled only once the required fields (name, default, dropdown choices) are filled.
  void updateOkButton();

private:
  ParameterObject::ParameterType currentType() const;

  Mode mode_;
  Validator validator_;
  QPushButton *okButton_ = nullptr;
  QFormLayout *form_ = nullptr;
  QLineEdit *name_ = nullptr;
  QComboBox *type_ = nullptr;
  QLineEdit *defaultValue_ = nullptr;
  QCheckBox *defaultBool_ = nullptr;  // shown instead of defaultValue_ for Booleans
  QCheckBox *useMin_ = nullptr;
  QDoubleSpinBox *min_ = nullptr;
  QCheckBox *useMax_ = nullptr;
  QDoubleSpinBox *max_ = nullptr;
  QCheckBox *useStep_ = nullptr;
  QDoubleSpinBox *step_ = nullptr;
  QPlainTextEdit *choices_ = nullptr;
  QSpinBox *maxLength_ = nullptr;
  QLineEdit *description_ = nullptr;
  QComboBox *group_ = nullptr;
  QLabel *note_ = nullptr;
  QLabel *error_ = nullptr;
};
