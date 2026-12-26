#pragma once

#include <QtWidgets/QDialog>

#include <cstdint>
#include <map>

class QLineEdit;

namespace osm
{
class EditableMapObject;
}  // namespace osm

class EditorDialog : public QDialog
{
  Q_OBJECT

public:
  EditorDialog(QWidget * parent, osm::EditableMapObject & emo);
private slots:
  void OnSave();

private:
  osm::EditableMapObject & m_feature;
  std::map<int8_t, QLineEdit *> m_nameFields;
};
