#include "adapters/Assembly.h"
#include <QFile>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace {
using namespace zx;
void check(bool valid,const char* why){
    if(!valid)throw std::runtime_error(why);
}
QByteArray read(const QString& path){
    QFile file(path);
    check(file.open(QIODevice::ReadOnly),"Missing sheet export.");
    return file.readAll();
}
void near(double actual,double expected){
    check(std::abs(actual-expected)<1e-10,"Inaccurate sheet export.");
}
void reject(const Component& part,const QString& path){
    try{exportSheet(part,path);}
    catch(const std::runtime_error&){return;}
    throw std::runtime_error("Invalid sheet export accepted.");
}
void drawing(const QByteArray& data,int rows,double length){
    QXmlStreamReader reader(data);
    int seen=0;
    bool folded=false,flat=false;
    while(!reader.atEnd()){
        if(reader.readNext()!=QXmlStreamReader::StartElement)continue;
        check(reader.name()!=u"script","Executable SVG content.");
        const auto attr=reader.attributes();
        if(reader.name()==u"svg"){
            near(attr.value("data-length-mm").toDouble(),length);
            near(attr.value("data-width-mm").toDouble(),48);
            flat=true;
        }
        if(reader.name()!=u"g")continue;
        if(attr.value("id")==u"folded")folded=true;
        if(attr.hasAttribute("data-direction")){
            check(attr.value("data-direction")==(seen%2?u"DOWN":u"UP"),"Incorrect SVG bend direction.");
            ++seen;
        }
    }
    check(!reader.hasError()&&seen==rows&&flat&&folded,"Incomplete SVG drawing.");
}
void test(){
    QTemporaryDir tmp;
    check(tmp.isValid(),"Temporary folder unavailable.");
    const auto csv=tmp.filePath("جدول.CSV");
    const auto dxf=tmp.filePath("blank.dxf");
    const auto svg=tmp.filePath("flat.svg");
    Component part;
    part.name="Z support";
    auto& f=part.shape;
    f.kind=Kind::Sheet;
    f.length=20;f.width=48;f.height=2;f.kFactor=.25;
    f.bends={{90,4,50},{-45,3,18}};
    exportSheet(part,csv);exportSheet(part,dxf);
    const auto first=4.5*std::numbers::pi_v<double>/2,second=3.5*std::numbers::pi_v<double>/4;
    const auto length=20+first+50+second+18;
    const auto rows=read(csv).split('\n');
    check(rows.size()==4&&rows[0].startsWith("\xef\xbb\xbf" "Component,Bend,"),"Incorrect CSV header or row count.");
    const auto a=rows[1].trimmed().split(','),b=rows[2].trimmed().split(',');
    check(a.size()==15&&b.size()==15&&a[2]=="UP"&&b[2]=="DOWN","Incorrect CSV columns.");
    near(a[3].toDouble(),90);near(a[4].toDouble(),4);near(a[5].toDouble(),20);
    near(a[6].toDouble(),first);near(a[7].toDouble(),20);near(a[8].toDouble(),20+first/2);
    near(a[9].toDouble(),20+first);near(a[10].toDouble(),50);near(a[11].toDouble(),length);
    near(a[12].toDouble(),48);near(a[13].toDouble(),2);near(a[14].toDouble(),.25);
    near(b[3].toDouble(),-45);near(b[5].toDouble(),50);near(b[6].toDouble(),second);
    near(b[7].toDouble(),70+first);near(b[8].toDouble(),70+first+second/2);
    near(b[9].toDouble(),length-18);near(b[10].toDouble(),18);
    const auto pattern=read(dxf);
    check(pattern.contains("$INSUNITS\r\n70\r\n4\r\n")&&pattern.count("\r\nLWPOLYLINE\r\n")==1&&
          pattern.contains("90\r\n4\r\n70\r\n1\r\n")&&pattern.count("\r\nLINE\r\n")==2&&
          pattern.count("\r\n8\r\nCUT\r\n")==1&&pattern.count("\r\n8\r\nBEND_UP\r\n")==1&&
          pattern.count("\r\n8\r\nBEND_DOWN\r\n")==1,"Incorrect DXF entities.");
    check(pattern.contains("10\r\n"+a[8]+"\r\n20\r\n0\r\n30\r\n0\r\n11\r\n"+a[8]+"\r\n21\r\n48\r\n"),
          "DXF bend position differs from schedule.");

    // The local flat blank must not inherit the assembly transform or user text.
    part.offset={100,8,2};part.angles={90,70,30};
    part.name=" \t=\"<script>\",\r\n & ورق";
    part.name.append(QChar(0xffff));
    exportSheet(part,dxf);exportSheet(part,csv);exportSheet(part,svg);
    check(read(dxf)==pattern,"Transformed DXF or unsafe layer names.");
    const auto safe=read(csv).split('\n');
    check(safe.size()==4&&safe[1].startsWith("\"'=\"\"<script>\"\", & ورق\","),"Unsafe CSV text.");
    const auto page=read(svg);
    drawing(page,2,length);
    check(page.contains("&lt;script&gt;")&&page.contains("&amp; ورق"),"Unsafe SVG text.");
    part.name="\u200b＠risk";
    exportSheet(part,csv);
    check(read(csv).contains("\"'＠risk\""),"Spreadsheet formula prefix escaped incorrectly.");

    auto many=part;
    many.shape.bends.clear();
    for(int i=0;i<12;++i)many.shape.bends.push_back({i%2?-30.:30.,2,12});
    exportSheet(many,svg);
    drawing(read(svg),12,20+12*(12+2.5*std::numbers::pi_v<double>/6));

    const auto bad=tmp.filePath("wrong.step");
    reject(part,bad);
    check(!QFile::exists(bad),"Invalid output created.");
    reject(part,tmp.filePath("missing/fail.dxf"));
    reject(Component{},dxf);
    f.bends={{90,4,20},{90,4,20},{90,4,20},{90,4,20}};
    reject(part,dxf);
    f.bends.clear();
    reject(part,dxf);
    check(read(dxf)==pattern,"Failed export changed the previous file.");
}
}

int main(){
    try{test();return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
