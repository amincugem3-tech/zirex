#include "WorkspaceFile.h"
#include <QDir>
#include <QFile>
#ifdef Q_OS_WIN
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace zx {
namespace {
#ifdef Q_OS_WIN
QString normalized(HANDLE handle){
    const DWORD n=GetFinalPathNameByHandleW(handle,nullptr,0,FILE_NAME_NORMALIZED);
    if(!n||n>32768)return {};
    std::wstring path(n,L'\0');
    DWORD size=GetFinalPathNameByHandleW(handle,path.data(),n,FILE_NAME_NORMALIZED);
    if(!size||size>=n)return {};
    return QString::fromWCharArray(path.data(),int(size));
}
bool matches(HANDLE handle,const QFileInfo& entry){
    BY_HANDLE_FILE_INFORMATION stat{};
    if(!GetFileInformationByHandle(handle,&stat)||
       (stat.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))return false;
    auto folder=QDir::toNativeSeparators(entry.absolutePath()).toStdWString();
    auto root=CreateFileW(folder.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                          nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(root==INVALID_HANDLE_VALUE)return false;
    auto parent=normalized(root);
    CloseHandle(root);
    if(parent.isEmpty())return false;
    if(!parent.endsWith('\\'))parent+='\\';
    return normalized(handle).compare(parent+entry.fileName(),Qt::CaseInsensitive)==0;
}
#endif

int openFile(const QFileInfo& entry){
    if(!entry.isFile()||entry.isSymLink()||entry.isShortcut())return -1;
#ifdef Q_OS_WIN
    auto path=QDir::toNativeSeparators(entry.absoluteFilePath()).toStdWString();
    auto handle=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(handle==INVALID_HANDLE_VALUE)return -1;
    if(matches(handle,entry)){
        int fd=_open_osfhandle(reinterpret_cast<intptr_t>(handle),_O_RDONLY|_O_BINARY);
        if(fd>=0)return fd;
    }
    CloseHandle(handle);
#else
    auto path=QFile::encodeName(entry.absoluteFilePath());
    auto fd=::open(path.constData(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(fd<0)return -1;
    struct stat s{};
    if(::fstat(fd,&s)==0&&S_ISREG(s.st_mode))return fd;
    ::close(fd);
#endif
    return -1;
}
bool openChecked(QFile& file,const QFileInfo& entry){
    const int fd=openFile(entry);
    if(fd<0)return false;
    if(file.open(fd,QFile::ReadOnly,QFileDevice::AutoCloseHandle))return true;
#ifdef Q_OS_WIN
    _close(fd);
#else
    ::close(fd);
#endif
    return false;
}
}
bool regularWorkspaceFile(const QFileInfo& entry){
    QFile file;
    return openChecked(file,entry);
}
bool snapshotWorkspaceFile(const QFileInfo& entry,const QString& dest){
    QFile source,out(dest);
    if(!openChecked(source,entry)||!out.open(QFile::WriteOnly|QFile::NewOnly))return false;
    qint64 remaining=entry.size();
    while(remaining>0){
        auto block=source.read(qMin<qint64>(remaining,256*1024));
        if(block.isEmpty()||out.write(block)!=block.size())return false;
        remaining-=block.size();
    }
    return source.atEnd()&&out.flush();
}
}
