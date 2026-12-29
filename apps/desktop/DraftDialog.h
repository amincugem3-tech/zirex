#pragma once
#include "adapters/Assembly.h"
#include "adapters/Draft.h"
class QWidget;
class QImage;
namespace zx {
void showDraftDialog(QWidget* parent, const Assembly&, const Build&, int selected);
QImage draftSheet(Body body, const QString& name, int id, const DraftAnalysis& analysis);
void testDraftDialog(const QString& picture={},bool sheet=false);
}
