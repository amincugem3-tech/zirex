#pragma once
#include "adapters/Assembly.h"
#include <QWidget>
#include <functional>

namespace zx {
class Viewport;
// Both gizmos follow one transaction. Every edit is expressed relative to
// the original document, independent of mouse sampling or preview frequency.
class TransformPanel : public QWidget {
public:
    virtual void start(const Assembly&,const Build&,int index)=0;
    virtual bool modified() const=0;
    virtual bool dragging() const=0;
    virtual void begin(int axis)=0;
    virtual void drag(double displacement)=0;
    virtual void release(bool keep)=0;
    virtual void readFields()=0;
    virtual Component candidate(const Assembly&,const Build&,int index) const=0;
    virtual void handles(Viewport&,const Assembly&,const Build& original,const Build& preview,int index) const=0;
    virtual void result(Vec origin,const QString& error={})=0;
    virtual QString status() const=0;
    std::function<void()> onPreview,onApply,onCancel;
};
}
