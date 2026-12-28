#include "adapters/WorkspaceFile.h"
#include "Agent.h"
#include "adapters/Exchange.h"
#include <QDir>
#include <QDateTime>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QSet>
#include <stdexcept>
#include <filesystem>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace zx::ai {
namespace {
bool safeName(const QString& name){
    static const QRegularExpression reserved(
        "^(con|prn|aux|nul|conin\\$|conout\\$|com[0-9¹²³]|lpt[0-9¹²³])$",
        QRegularExpression::CaseInsensitiveOption);
    static const QSet<QString> suffixes{"zasm","zmotion","zirex","step","stp","stl","3mf","glb","dxf","svg",
        "scad","png","blend","csv","json","fcstd"};
    if(name.isEmpty()||name.size()>160||name.startsWith('.')||name.endsWith('.')||
       name.trimmed()!=name||reserved.match(name.section('.',0,0).trimmed()).hasMatch())return false;
    for(auto ch:name)
        if(ch.unicode()<32||QStringLiteral("<>:\"/\\|?*").contains(ch)||ch.unicode()==127)return false;
    return suffixes.contains(QFileInfo(name).suffix().toLower());
}
void checkName(const QString& name){
    if(!safeName(name))
        throw std::runtime_error("Use a single supported CAD or image filename inside the workspace. Paths are not allowed.");
}
}
QStringList Context::files()const{
    QStringList names;
    for(auto& f:QDir(workspace).entryInfoList(QDir::Files|QDir::NoSymLinks,QDir::Name))
        if(safeName(f.fileName())&&regularWorkspaceFile(f))names.append(f.fileName());
    return names;
}

QString Context::input(QString name)const{
    checkName(name);
    auto src=QDir(workspace).absoluteFilePath(name);
    const auto target=QDir(staging).filePath("input/"+name);
    if(snapshots.contains(name))return target;
    QFileInfo info(src);
    if(!regularWorkspaceFile(info)||info.canonicalPath()!=QDir(workspace).canonicalPath())
        throw std::runtime_error("Input must be an existing regular file in this workspace.");
    if(info.size()<=0||info.size()>64LL*1024*1024)
        throw std::runtime_error("Expected a non-empty input of at most 64 MiB.");
    if(info.suffix().toLower()=="zirex"){
        for(auto side:{"-wal","-shm","-journal"})if(QFileInfo::exists(src+side))
            throw std::runtime_error("Close or save the active part as a standalone snapshot first.");
    }
    if(!QDir(staging).mkpath("input")||!snapshotWorkspaceFile(info,target))
        throw std::runtime_error("Cannot make an isolated copy of the input.");
    if(!regularWorkspaceFile(QFileInfo(target))||QFileInfo(target).size()!=info.size()||
       QFileInfo(src).lastModified()!=info.lastModified())
        throw std::runtime_error("Input changed during capture. Save a stable copy and retry.");
    snapshots.append(name);
    return target;
}
QString Context::output(QString name){
    if(readOnly)throw std::runtime_error("This workspace is read-only.");
    checkName(name);
    if(!target.isEmpty()&&target!=name)throw std::runtime_error("Only one output is allowed per tool.");
    auto dst=QDir(workspace).absoluteFilePath(name);
    if(QFileInfo::exists(dst)||QFileInfo(dst).isSymLink())
        throw std::runtime_error("Output already exists. Choose a new filename.");
    target=name;
    return QDir(staging).filePath(name);
}

QString sha256(const QString& path){
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if(!file.open(QFile::ReadOnly)||!hash.addData(&file))
        throw std::runtime_error("Cannot fingerprint the file.");
    return QString::fromLatin1(hash.result().toHex());
}
void Context::publish(Json& result){
    if(target.isEmpty())return;
    const auto file=QDir(staging).filePath(target);
    const auto dst=QDir(workspace).filePath(target);
    QFileInfo f(file);
    if(!regularWorkspaceFile(f)||f.size()<=0)throw std::runtime_error("The worker produced no valid output.");
    result["output"]=target;
    result["bytes"]=double(f.size());
    result["sha256"]=sha256(file);
    // Never replace another client's result, even if it appeared mid-call.
#ifdef Q_OS_WIN
    if(!MoveFileExW(nativePath(QDir::toNativeSeparators(file)).c_str(),
                    nativePath(QDir::toNativeSeparators(dst)).c_str(),0))
#else
    std::error_code ec;
    std::filesystem::create_hard_link(nativePath(file),nativePath(dst),ec);
    if(ec)
#endif
        throw std::runtime_error("Cannot publish the file. Check workspace access or choose a new output name.");
}
}
