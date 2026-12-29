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
#include "gui/parameter/ParameterDefinitionDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <limits>
#include <string>

#include "utils/printutils.h"

using ParameterSourceRewriter::ParameterDefinition;
using Type = ParameterObject::ParameterType;

namespace {

QDoubleSpinBox *makeNumberBox(QWidget *parent)
{
  auto *box = new QDoubleSpinBox(parent);
  box->setDecimals(6);
  box->setRange(-1e9, 1e9);
  return box;
}

// A checkbox enabling an optional numeric field, laid out on one row.
QWidget *optionalRow(QCheckBox *check, QDoubleSpinBox *box, QWidget *parent)
{
  auto *row = new QWidget(parent);
  auto *layout = new QHBoxLayout(row);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(check);
  layout->addWidget(box, 1);
  box->setEnabled(false);
  QObject::connect(check, &QCheckBox::toggled, box, &QWidget::setEnabled);
  return row;
}

void setOptional(QCheckBox *check, QDoubleSpinBox *box, const std::optional<double>& value)
{
  check->setChecked(value.has_value());
  if (value) box->setValue(*value);
}

std::optional<double> getOptional(const QCheckBox *check, const QDoubleSpinBox *box)
{
  if (!check->isChecked()) return std::nullopt;
  return box->value();
}

}  // namespace

ParameterDefinitionDialog::ParameterDefinitionDialog(Mode mode, const ParameterDefinition& initial,
                                                     const QStringList& groups, QWidget *parent)
  : QDialog(parent), mode_(mode)
{
  setWindowTitle(mode == Mode::Add ? _("Add Parameter") : _("Edit Parameter"));

  auto *layout = new QVBoxLayout(this);
  form_ = new QFormLayout();
  layout->addLayout(form_);

  name_ = new QLineEdit(QString::fromStdString(initial.name), this);
  form_->addRow(_("Name *:"), name_);

  type_ = new QComboBox(this);
  type_->addItem(_("Number"), static_cast<int>(Type::Number));
  type_->addItem(_("Boolean"), static_cast<int>(Type::Bool));
  type_->addItem(_("String"), static_cast<int>(Type::String));
  type_->addItem(_("Vector"), static_cast<int>(Type::Vector));
  type_->addItem(_("Dropdown"), static_cast<int>(Type::Enum));
  type_->setCurrentIndex(type_->findData(static_cast<int>(initial.type)));
  form_->addRow(_("Type:"), type_);

  defaultValue_ = new QLineEdit(QString::fromStdString(initial.defaultValue), this);
  form_->addRow(_("Default value *:"), defaultValue_);
  // A Boolean's default is a checkbox: nothing to type, nothing to get wrong.
  defaultBool_ = new QCheckBox(_("Checked (true)"), this);
  defaultBool_->setChecked(initial.type == Type::Bool && initial.defaultValue == "true");
  form_->addRow(_("Default value:"), defaultBool_);

  useMin_ = new QCheckBox(this);
  min_ = makeNumberBox(this);
  form_->addRow(_("Minimum:"), optionalRow(useMin_, min_, this));
  useMax_ = new QCheckBox(this);
  max_ = makeNumberBox(this);
  form_->addRow(_("Maximum:"), optionalRow(useMax_, max_, this));
  useStep_ = new QCheckBox(this);
  step_ = makeNumberBox(this);
  step_->setMinimum(0);
  form_->addRow(_("Step:"), optionalRow(useStep_, step_, this));
  setOptional(useMin_, min_, initial.minimum);
  setOptional(useMax_, max_, initial.maximum);
  setOptional(useStep_, step_, initial.step);

  choices_ = new QPlainTextEdit(
    QString::fromStdString(ParameterSourceRewriter::formatChoices(initial.choices)), this);
  choices_->setPlaceholderText(_("One per line: value, or value: label"));
  choices_->setTabChangesFocus(true);
  form_->addRow(_("Choices *:"), choices_);

  maxLength_ = new QSpinBox(this);
  maxLength_->setRange(0, std::numeric_limits<int>::max());
  maxLength_->setSpecialValueText(_("No limit"));
  maxLength_->setValue(initial.maxLength ? static_cast<int>(*initial.maxLength) : 0);
  form_->addRow(_("Max length:"), maxLength_);

  description_ = new QLineEdit(QString::fromStdString(initial.description), this);
  description_->setPlaceholderText(_("Shown in the Customizer above the control"));
  form_->addRow(_("Description:"), description_);

  group_ = new QComboBox(this);
  group_->setEditable(true);
  group_->addItem(QString());  // the implicit "Parameters" group
  group_->addItems(groups);
  group_->setCurrentText(QString::fromStdString(initial.group));
  group_->lineEdit()->setPlaceholderText(_("Pick a group, or type a new group name"));
  group_->setToolTip(
    _("Choose an existing group, or type a new name to create that group. Leave empty for "
      "the default \"Parameters\" group."));
  form_->addRow(_("Group:"), group_);

  note_ = new QLabel(this);
  note_->setWordWrap(true);
  note_->hide();
  layout->addWidget(note_);

  error_ = new QLabel(this);
  error_->setWordWrap(true);
  error_->setStyleSheet("color: red;");
  error_->hide();
  layout->addWidget(error_);

  auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  connect(buttons, &QDialogButtonBox::accepted, this, &ParameterDefinitionDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  layout->addWidget(buttons);
  okButton_ = buttons->button(QDialogButtonBox::Ok);

  connect(type_, qOverload<int>(&QComboBox::currentIndexChanged), this,
          &ParameterDefinitionDialog::updateFieldVisibility);
  connect(type_, qOverload<int>(&QComboBox::currentIndexChanged), this,
          &ParameterDefinitionDialog::updateOkButton);
  connect(name_, &QLineEdit::textChanged, this, &ParameterDefinitionDialog::updateOkButton);
  connect(defaultValue_, &QLineEdit::textChanged, this, &ParameterDefinitionDialog::updateOkButton);
  connect(choices_, &QPlainTextEdit::textChanged, this, &ParameterDefinitionDialog::updateOkButton);
  updateFieldVisibility();
  updateOkButton();
  setMinimumWidth(420);
}

ParameterObject::ParameterType ParameterDefinitionDialog::currentType() const
{
  return static_cast<Type>(type_->currentData().toInt());
}

void ParameterDefinitionDialog::updateFieldVisibility()
{
  const Type type = currentType();
  const bool ranged = type == Type::Number || type == Type::Vector;
  auto show = [this](QWidget *field, bool visible) {
    field->setVisible(visible);
    if (QWidget *label = form_->labelForField(field)) label->setVisible(visible);
  };
  show(useMin_->parentWidget(), ranged);
  show(useMax_->parentWidget(), ranged);
  show(useStep_->parentWidget(), ranged);
  show(choices_, type == Type::Enum);
  show(maxLength_, type == Type::String);
  show(defaultValue_, type != Type::Bool);
  show(defaultBool_, type == Type::Bool);

  switch (type) {
  case Type::Number: defaultValue_->setPlaceholderText("10"); break;
  case Type::Bool: defaultValue_->setPlaceholderText("true / false"); break;
  case Type::String: defaultValue_->setPlaceholderText(_("text, without quotes")); break;
  case Type::Vector: defaultValue_->setPlaceholderText("[10, 20, 30]"); break;
  case Type::Enum: defaultValue_->setPlaceholderText(_("one of the choice values")); break;
  }
  adjustSize();
}

ParameterDefinition ParameterDefinitionDialog::definition() const
{
  ParameterDefinition def;
  def.name = name_->text().trimmed().toStdString();
  def.type = currentType();
  def.defaultValue = defaultValue_->text().toStdString();
  if (def.type != Type::String) def.defaultValue = defaultValue_->text().trimmed().toStdString();
  if (def.type == Type::Bool) def.defaultValue = defaultBool_->isChecked() ? "true" : "false";
  if (def.type == Type::Number || def.type == Type::Vector) {
    def.minimum = getOptional(useMin_, min_);
    def.maximum = getOptional(useMax_, max_);
    def.step = getOptional(useStep_, step_);
  }
  if (def.type == Type::Enum) {
    def.choices = ParameterSourceRewriter::parseChoices(choices_->toPlainText().toStdString());
  }
  if (def.type == Type::String && maxLength_->value() > 0) {
    def.maxLength = static_cast<size_t>(maxLength_->value());
  }
  def.description = description_->text().trimmed().toStdString();
  def.group = group_->currentText().trimmed().toStdString();
  return def;
}

void ParameterDefinitionDialog::setNote(const QString& note)
{
  note_->setText(note);
  note_->setVisible(!note.isEmpty());
}

void ParameterDefinitionDialog::accept()
{
  const ParameterDefinition def = definition();
  std::string error;
  std::string literal, annotation;
  if (!ParameterSourceRewriter::validateName(def.name, error) ||
      !ParameterSourceRewriter::formatDefinition(def, literal, annotation, error) ||
      (validator_ && !(error = validator_(def)).empty())) {
    error_->setText(QString::fromStdString(error));
    error_->show();
    return;
  }
  QDialog::accept();
}

void ParameterDefinitionDialog::updateOkButton()
{
  if (!okButton_) return;
  bool complete = !name_->text().trimmed().isEmpty();
  // A string parameter may default to empty text; every other type needs a value.
  if (currentType() != Type::String && currentType() != Type::Bool) {
    complete = complete && !defaultValue_->text().trimmed().isEmpty();
  }
  if (currentType() == Type::Enum) {
    complete = complete && !choices_->toPlainText().trimmed().isEmpty();
  }
  okButton_->setEnabled(complete);
  okButton_->setToolTip(complete ? QString() : QString(_("Fill in the fields marked *")));
}
