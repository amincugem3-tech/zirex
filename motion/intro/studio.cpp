// Small offline software renderer for the Blender ident. Build with
// c++ -std=c++20 -O3 -ffast-math -fopenmp studio.cpp -o studio
// The only input format is the private, trusted scene.bin produced by scene.py.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace std;

struct V{
    float x=0,y=0,z=0;
    V operator+(V a) const {return {x+a.x,y+a.y,z+a.z};}
    V operator-(V a) const {return {x-a.x,y-a.y,z-a.z};}
    V operator*(V a) const {return {x*a.x,y*a.y,z*a.z};}
    V operator*(float s) const {return {x*s,y*s,z*s};}
    float dot(V a) const {return x*a.x+y*a.y+z*a.z;}
    V unit() const {return *this*(1.f/sqrtf(max(1.e-12f,dot(*this))));}
};
float sq(float a){return a*a;}
float sat(float v){return clamp(v,0.f,1.f);}
float ease(float x,float a,float b){float v=sat((x-a)/(b-a));return v*v*(3-2*v);}
float bell(float x){return expf(-x*x);}
float power5(float x){return x*x*x*x*x;}
V mix(V a,V b,float u){return a+(b-a)*u;}
const V white{1,1,1},ice{.18,.78,1},honey{1,.38,.07};
struct Matrix{
    float m[4][4];
    V col(int i) const{return {m[0][i],m[1][i],m[2][i]};}
    V transform(V p)const{return col(0)*p.x+col(1)*p.y+col(2)*p.z;}
    V inverseRotation(V v)const{return {v.dot(col(0)),v.dot(col(1)),v.dot(col(2))};}
};
struct Vertex{V p,n;};
struct Mesh{
    int mat,group;
    vector<Vertex> verts;
    vector<array<int,3>> faces;
};
struct Point{float x,y,z;V normal;};
struct Sample{float depth=0;V n;int mat=7,group=0;};
struct Frame{Matrix cam;vector<Matrix> transforms;};
struct Scene{
    vector<Mesh> meshes;
    vector<Frame> frames;
    template<class T> void read(istream& f,T* ptr,size_t n=1){
        if(!f.read((char*)ptr, n*sizeof(T)))throw runtime_error("Incomplete Blender geometry");
    }
    Scene(const char* path){
        ifstream f(path,ios::binary);
        int n,k;
        read(f,&n);read(f,&k);
        if(n<1||n>500||k!=300)throw runtime_error("Unexpected scene dimensions");
        meshes.resize(n);
        for(auto& ob:meshes){
            int vc,fc;
            read(f,&ob.mat);read(f,&ob.group);read(f,&vc);read(f,&fc);
            if(vc<=0||vc>1000000||fc<=0||fc>1000000)throw runtime_error("Invalid mesh");
            ob.verts.resize(vc);ob.faces.resize(fc);
            read(f,ob.verts.data(),vc);read(f,ob.faces.data(),fc);
            for(auto tri:ob.faces)for(int j:tri)if(j<0||j>=vc)throw runtime_error("Invalid triangle");
        }
        frames.resize(k);
        for(auto& fr:frames){read(f,&fr.cam);fr.transforms.resize(n);read(f,fr.transforms.data(),n);}
    }
};
constexpr int S=1024;
struct Pass{
    int w,h;
    float focal,t,raise,glint;
    Matrix cam;
    vector<Sample> screen;
    vector<float> shadow,penumbra;
    vector<V> hdr;
    Pass(int width,int height):w(width),h(height),focal(w*52.f/36),screen(w*h),shadow(S*S),hdr(w*h){}
    Point project(V p,V n,bool light){
        if(light)return {(p.x+.41f*p.z+8)*64,(p.y-.45f*p.z+8)*64,p.z+10,n};
        V q=cam.inverseRotation(p-cam.col(3));
        float inv=1.f/max(.015f,-q.z);
        return {w*.5f+q.x*focal*inv,h*.5f-q.y*focal*inv,inv,n*inv};
    }
    template<bool light> void triangle(Point a,Point b,Point c,int mat,int group){
        int width=light?S:w,height=light?S:h;
        int left=max(0,int(ceil(min({a.x,b.x,c.x})-.5f)));
        int right=min(width-1,int(floor(max({a.x,b.x,c.x})-.5f)));
        int top=max(0,int(ceil(min({a.y,b.y,c.y})-.5f)));
        int bottom=min(height-1,int(floor(max({a.y,b.y,c.y})-.5f)));
        if(left>right||top>bottom)return;
        float bx=b.x-a.x,by=b.y-a.y,cx=c.x-a.x,cy=c.y-a.y;
        float det=bx*cy-cx*by;
        if(abs(det)<1.e-8f)return;
        bx/=det;by/=det;cx/=det;cy/=det;
        for(int y=top;y<=bottom;++y){
            float dy=y+.5f-a.y;
            for(int x=left;x<=right;++x){
                float dx=x+.5f-a.x;
                float u=dx*cy-dy*cx,v=dy*bx-dx*by,r=1-u-v;
                if(min({u,v,r})<-.00001f)continue;
                float z=r*a.z+u*b.z+v*c.z;
                // Trace the dimension from both axes to the centre.
                if(group==5){
                    V ray=cam.transform({(x+.5f-w*.5f)/focal,(h*.5f-y-.5f)/focal,-1});
                    V p=cam.col(3)+ray*(1.f/z);
                    float delay=max(0.f,p.y)*2.1f+max(0.f,1.35f-abs(p.x))*2.4f;
                    if(t<30+delay||t>55-delay*.53f)continue;
                }
                int index=y*width+x;
                if constexpr(light)shadow[index]=max(shadow[index],z);
                else if(z>screen[index].depth)screen[index]={z,a.normal*r+b.normal*u+c.normal*v,mat,group};
            }
        }
    }
    void raster(const Scene& scene,const Frame& frame){
        fill(screen.begin(),screen.end(),Sample{});
        fill(shadow.begin(),shadow.end(),0);
        vector<Point> points;
        for(size_t i=0;i<scene.meshes.size();++i){
            auto& ob=scene.meshes[i];Matrix m=frame.transforms[i];
            if(ob.group==4 && t>=75)continue;
            if(ob.group==3 && t<46)continue;
            if(ob.group==5 && (t<30||t>55))continue;
            if(ob.group==2&&m.col(3).z<-.76f)continue;
            // Keep the tooling bed visible as the camera moves above it.
            if(ob.group==1)m.m[2][3]=0;
            points.resize(ob.verts.size());
            for(int light=0;light<=(ob.group==2||ob.group==3||ob.group==4);++light){
                for(size_t k=0;k<points.size();++k){
                    auto v=ob.verts[k];
                    V n=m.transform(v.n).unit();
                    points[k]=project(m.transform(v.p)+m.col(3),n,light);
                }
                for(auto [a,b,c]:ob.faces){
                    if(light)triangle<true>(points[a],points[b],points[c],ob.mat,ob.group);
                    else triangle<false>(points[a],points[b],points[c],ob.mat,ob.group);
                }
            }
        }
    }
    void diffuseShadow(){
        vector<float> tmp(S*S);
        penumbra.resize(S*S);
        for(int i=0;i<S*S;i++)penumbra[i]=shadow[i]>9.21f?1.f:0.f;
        for(int pass=0;pass<3;++pass){
            constexpr int r=10;
            for(int y=0;y<S;y++){
                float sum=0;
                for(int x=-r;x<S;++x){
                    if(x+r<S)sum+=penumbra[y*S+x+r];
                    if(x>r)sum-=penumbra[y*S+x-r-1];
                    if(x>=0)tmp[y*S+x]=sum/(2*r+1);
                }
            }
            for(int x=0;x<S;x++){
                float sum=0;
                for(int y=-r;y<S;++y){
                    if(y+r<S)sum+=tmp[(y+r)*S+x];
                    if(y>r)sum-=tmp[(y-r-1)*S+x];
                    if(y>=0)penumbra[y*S+x]=sum/(2*r+1);
                }
            }
        }
    }
    float visibility(V p)const{
        auto q=Point{(p.x+.41f*p.z+8)*64,(p.y-.45f*p.z+8)*64,p.z+10,{}};
        if(q.x<2||q.y<2||q.x>=S-2||q.y>=S-2)return 1;
        if(p.z<-.74f)return 1.f-.95f*penumbra[int(q.y)*S+int(q.x)];
        float sum=0;
        for(int i=-1;i<=1;++i)for(int j=-1;j<=1;++j){
            int ix=int(q.x)+i,iy=int(q.y)+j;
            float dx=q.x-ix-.5f,dy=q.y-iy-.5f;
            if(shadow[iy*S+ix]>q.z+.024f)sum+=(1.5f-abs(dx))*(1.5f-abs(dy));
        }
        return max(.06f,1-sum*.22f);
    }
    V light(V p,V n,V eye,int mat,int group,float x,float y,int k)const{
        float front=abs(n.dot(eye));
        float fresnel=power5(1-sat(front));
        V r=n*(2*n.dot(eye))-eye;
        float edge=sat(1-n.z);
        float beam=bell((p.x-.38f*p.y-glint)*1.24f);
        float skim=bell((p.x-.38f*p.y-glint+.25f)*6.f);
        float key=bell((r.x+.46f+.07f*p.x)*4.5f)*bell((r.y-.45f)*1.25f);
        float top=bell((r.y-.67f+.056f*p.y)*10.f);
        float rail=bell((r.x+r.z*.09f-.85f)*13.f);
        float bounce=bell((r.y+.74f)*6.f);
        float bright=bell((r.x+r.y*.32f+.5f)*15.f);
        V env=V{.44,.68,1}*(rail*2.7f+top*3.4f+key*1.1f)+V{1,.79,.51}*(bounce*.95f)
             +white*(bright*1.7f+fresnel*.87f);
        V bed={.001,.0025,.0067f};
        bed=bed+V{.003,.022,.042}*expf(-sq((x+.10f)*1.15f)-sq((y-.99f)*1.65f))
               +V{.004,.012,.024}*expf(-sq((x+.68f)*2.1f)-sq((y+.47f)*1.2f))
               +V{.008,.003,.001}*expf(-sq((x-.91f)*2)-sq((y+.93f)*1.4f));
        float wash=bell((x+.48f)*2.5f)*bell((y+.05f)*1.45f);
        bed=bed+V{.005,.009,.016}*wash;
        if(group==0){
            float layout=0;
            if(t<112){
                float a=p.x*3.14159f,b=p.y*3.14159f;
                layout=(bell(sin(a)*55.f)+bell(sin(b)*55.f))*.014f
                       +bell(sin(a)*9.f)*bell(sin(b)*9.f)*.069f;
            }
            return bed*(.67f+.33f*visibility(p))+ice*(layout*(1-ease(t,65,112)));
        }
        float vis=visibility(p);
        V color{};
        if(mat<=3){
            constexpr V coats[]={{1.45,.31,.009},{1.31,.119,.002},{1.18,.058,.001},{.025,.87,1.03}};
            V coat=coats[mat];
            float tilt=.71f*n.z+.34f*n.y-.55f*n.x;
            float sheen=.78f+.27f*n.z-.048f*(p.x+3.7f*raise)+.09f*p.y;
            color=coat*((.092f+max(0.f,tilt)*1.27f)*sheen*(.63f+.37f*vis));
            color=color+(env*(coat*.76f+white*.24f))*(.065f+edge*.44f);
            color=color+white*(.018f*key+.041f*top)+coat*(.53f*beam);
            color=color+white*((.091f*beam+.074f*skim)*(.4f+.6f*n.z));
            if(mat==3)color=color+ice*(2.5f*bell((t-104)*.39f)+.20f);
            float brush=sin((p.x+.12f*p.y+9*p.z)*160)*.013f;
            float studio=bell((p.x-.31f*p.y+.6f-.82f*sin(t*.097f))*2.5f);
            color=color*(.90f+.12f*p.y+brush+.31f*studio);
            color=color+white*pow(sat(edge+.05f),1.8f)*bell((p.x-.34f*p.y-2*glint)*2.8f)*1.8f;
            color=color+V{.66,.86,1}*(.39f*fresnel);
        }else if(mat>=11&&mat<=13){
            // Brushed axial surfaces. The anisotropy follows each spinning hub.
            V alloy=mat==11?V{1.35f,.348f,.027f}:mat==12?V{.059f,.25f,.379f}:V{.54f,.67f,.81f};
            float ax=p.x<(1.35f-.3375f-.06f)?p.x+1.35f:p.x-1.35f;
            float radius=hypotf(ax,p.y);
            float turned=sin(radius*380.f)*.020f+sin(radius*530.f)*.011f;
            float lathe=bell((ax+.57f*p.y-.05f)*4.5f/(.35f+radius));
            float band=bell((p.x-.45f*p.y+.8f-.8f*sin(t*.126f))*1.56f);
            float slope=.69f*n.z+.37f*n.y-.67f*n.x;
            float shine=bell((ax-.65f*p.y+sin(t*.19f)*.35f)*4.0f/(.14f+radius));
            float machined=.62f+.09f*p.y+turned+.27f*lathe+.26f*shine;
            float contrast=.43f+.57f*vis;
            color=alloy*((.086f+.84f*max(0.f,slope)+.19f*lathe+.42f*band+.43f*beam)*machined*contrast);
            color=color+(env*(alloy*.68f+white*.32f))*(.065f+edge*.38f)*contrast;
            color=color+white*((.19f*lathe+.026f*band+.087f*skim+.045f*key+.085f*shine)*contrast+.04f*fresnel);
            if(mat==13)color=color*(.78f+.37f*lathe);
        }else if(mat==14)color=ice*.68f;
        else if(mat==5){
            float slope=.85f*n.z+.32f*n.y-.35f*n.x;
            float line=bell((p.y+.15f*p.x-.72f)*2.f);
            color=V{.72f,.89f,1}*((.105f+max(0.f,slope)*1.7f)*(.91f+.40f*p.y+.24f*line));
            color=color+env*(.16f+edge*.62f)+white*(1.2f*beam+.38f*skim);
            color=color*ease(p.z,-.78f,.15f);
        }else if(mat==9)color=ice*(group==1?1.15f:2.6f);
        else if(mat==10)color=honey*(group==1?1.7f:2.25f);
        else if(mat==8)color=V{.16,.365,.46}*(.45f+.55f*vis);
        else{
            float striation=.93f+.07f*sinf((p.x*.1f+p.y+p.z)*712);
            color=(V{.005,.012,.029}*(.38f+.52f*n.z+.25f*beam)+env*(.032f+edge*.054f))*(.68f+vis*.32f);
            if(mat==4)color=(color*3.1f+V{.024,.050,.093}*(.52f+.48f*vis))*striation;
            if(group==3)color=color+V{.006,.010,.017}*(.7f+.15f*sin(p.z*400));
        }
        // A single illuminated section plane resolves blueprint lines into
        // enamel and polished metal. Discontinuities in depth or normals
        // describe the visible silhouette and pockets at this camera angle.
        float cut=p.x-.33f*p.y+1.67f-5.22f*ease(t,-3,37);
        if(t<37&&group==4&&mat!=14&&mat!=10&&mat!=9&&mat!=8&&cut>-.25f){
            int d=max(1,w/1660);
            float contour=0;
            for(int j:{k-d,k+d,k-w*d,k+w*d}){
                if(j<0||j>=w*h)continue;
                auto& near=screen[j];
                if(near.group!=group||abs(near.depth-screen[k].depth)>.049f*sq(screen[k].depth))
                    contour=1.f;
                else contour=max(contour,sat((1-abs(n.dot(near.n.unit())))*5.f));
            }
            float grid=bell(sin(p.x*12.566f)*14.f)+bell(sin(p.y*12.566f)*14.f);
            V drawing=bed+ice*(.013f+.035f*grid+.43f*contour+.025f*fresnel)+color*.036f;
            color=mix(color,drawing,ease(cut,-.02f,.02f));
            color=color+ice*(.21f*bell(cut*9.f)+1.55f*bell(cut*125.f));
        }
        if(group==5)color=color*(.99f+.11f*sin(t*.34f));
        if(t>54.f&&group==4)color=mix(color,bed,ease(t,55,72));
        if(group==3&&t<98){
            float along=p.x+.22f*p.y+4.1f-8.3f*ease(t,60,98);
            V draft=bed*1.6f+V{.022f,.096f,.137f}*(.6f+.24f*n.z);
            draft=draft+ice*(.46f*bell((n.z-.76f)*8)+.3f*fresnel);
            if(mat==9||mat==10)draft=color*.64f;
            color=mix(color,draft,ease(along,-.06f,.06f))+ice*(.3f*bell(along*6.f)+1.35f*bell(along*98.f));
        }
        if(group==1){
            float dist=hypotf(p.x+3.71f*raise,p.y);
            float reflect=bell((dist-1.10f)*1.2f);
            if(mat==6)color=bed*.71f+color*.29f;
            color=color*(.14f+vis*.82f)+honey*(.019f*reflect);
            if(mat==9)color=color*(.85f+.37f*sin(t*.22f));
            color=mix(color,bed*(.67f+.33f*vis),ease(t,92,126));
        }
        return color;
    }
    void draw(const Scene& scene,int index,int supersample){
        cam=scene.frames[index].cam;t=index*.5f;raise=ease(t,89,126);
        glint=t<60?-5+11*ease(t,0,60):-7+15*ease(t,87,142);
        raster(scene,scene.frames[index]);diffuseShadow();
        auto shade=[&](float x,float y,const Sample& s,int k){
            V ray=cam.transform({(x-w*.5f)/focal,(h*.5f-y)/focal,-1});
            V p=cam.col(3)+ray*(1.f/max(.01f,s.depth));
            float u=x*2/w-1,v=1-y*2/h;
            V c=light(p,s.n.unit(),ray.unit()*-1,s.mat,s.group,u,v,k);
            return c*(1-.37f*(u*u+v*v)*.57f);
        };
        // At 2x, keep full subpixel coverage for silhouettes, pockets,
        // dissimilar normals and the moving laser. On a continuous surface
        // compute lighting at the pixel centre and share it across samples.
        int step=supersample==2?2:1;
        #pragma omp parallel for schedule(dynamic,16)
        for(int y=0;y<h;y+=step)for(int x=0;x<w;x+=step){
            int k=y*w+x;
            const auto& a=screen[k];
            if(step==2){
                int group=a.group;
                const auto& b=screen[k+1];
                const auto& c=screen[k+w];
                const auto& d=screen[k+w+1];
                auto same=[&](const Sample& p){
                    return p.mat==a.mat && p.group==group &&
                        abs(a.depth-p.depth)<.018f*sq(a.depth) &&
                        p.n.dot(a.n)>.9997f*p.depth*a.depth;
                };
                if(same(b)&&same(c)&&same(d)){
                    float z=.25f*(a.depth+b.depth+c.depth+d.depth);
                    bool full=false;
                    if((group==4&&t<37)||(group==3&&t<98)){
                        V ray=cam.transform({(x+1-w*.5f)/focal,(h*.5f-y-1)/focal,-1});
                        V p=cam.col(3)+ray*(1.f/z);
                        // Preserve subpixel lines in the construction pass.
                        if(group==4)full=p.x-.33f*p.y+1.67f-5.22f*ease(t,-3,37)>-.06f;
                        else full=abs(p.x+.22f*p.y+4.1f-8.3f*ease(t,60,98))<.055f;
                    }
                    if(!full){
                        V v=shade(x+1,y+1,{z,a.n+b.n+c.n+d.n,a.mat,group},k);
                        hdr[k]=hdr[k+1]=hdr[k+w]=hdr[k+w+1]=v;
                        continue;
                    }
                }
            }
            for(int j=0;j<step;++j)for(int i=0;i<step;++i){
                int id=k+i+w*j;
                hdr[id]=shade(x+i+.5f,y+j+.5f,screen[id],id);
            }
        }
    }
    vector<V> glow(int block)const{
        int bw=w/block,bh=h/block;
        vector<V> light(bw*bh),temp(bw*bh);
        for(int y=0;y<bh*block;++y)for(int x=0;x<bw*block;++x){
            int k=y/block*bw+x/block;
            auto p=hdr[y*w+x];float v=max({p.x,p.y,p.z});
            light[k]=light[k]+p*(sat(v-.6f)*(screen[y*w+x].mat==5?.24f:1.f)/(block*block));
        }
        for(int k=0;k<3;++k){
            for(int y=0;y<bh;++y)for(int x=0;x<bw;++x){
                V sum{};
                for(int d=-3;d<=3;++d)sum=sum+light[y*bw+clamp(x+d,0,bw-1)];
                temp[y*bw+x]=sum*(1.f/7);
            }
            for(int y=0;y<bh;++y)for(int x=0;x<bw;++x){
                V sum{};
                for(int d=-3;d<=3;++d)sum=sum+temp[clamp(y+d,0,bh-1)*bw+x];
                light[y*bw+x]=sum*(1.f/7);
            }
        }
        return light;
    }
    void output(int aa)const{
        int width=w/aa,height=h/aa;
        vector<unsigned char> data(width*height*3);
        auto narrow=glow(aa*3),wide=glow(aa*12);
        auto fetch=[&](const vector<V>& grid,int size,int x,int y){
            int nx=width/size,ny=height/size;
            float u=clamp((x+.5f)/size-.5f,0.f,nx-1.001f);
            float v=clamp((y+.5f)/size-.5f,0.f,ny-1.001f);
            int i=int(u)+int(v)*nx;
            return mix(mix(grid[i],grid[i+1],u-int(u)),mix(grid[i+nx],grid[i+nx+1],u-int(u)),v-int(v));
        };
        #pragma omp parallel for
        for(int y=0;y<height;++y)for(int x=0;x<width;++x){
            V rgb{};
            for(int yy=0;yy<aa;++yy)for(int xx=0;xx<aa;++xx)
                rgb=rgb+hdr[(y*aa+yy)*w+x*aa+xx];
            rgb=rgb*(1.f/(aa*aa))+fetch(narrow,3,x,y)*.041f+fetch(wide,12,x,y)*.031f;
            int k=(y*width+x)*3;
            unsigned hsh=unsigned(k)*2654435761u;
            hsh=(hsh^(hsh>>15))*2246822519u;
            float dither=float(hsh&255)/255;
            for(float q:{rgb.x,rgb.y,rgb.z}){
                float v=sqrtf(1-expf(-max(0.f,q)*1.54f));
                data[k++]=static_cast<unsigned char>(min(255.f,255*v+dither));
            }
        }
        if(fwrite(data.data(),1,data.size(),stdout)!=data.size())throw runtime_error("Cannot write RGB frame.");
    }
};
int main(int argc,char** argv){
    if(argc!=7){cerr<<"studio scene.bin width height supersample start end > out.rgb\n";return 1;}
    int w=atoi(argv[2]),h=atoi(argv[3]),aa=atoi(argv[4]),first=atoi(argv[5]),last=atoi(argv[6]);
    if(w<160||h<90||aa<1||aa>4||first<1||first>last||last>300||w>3840||h>2160)return 1;
    Scene scene(argv[1]);
    Pass pass(w*aa,h*aa);
    for(int f=first;f<=last;++f){
        pass.draw(scene,f-1,aa);
        pass.output(aa);
        cerr<<"Frame "<<f<<" / 300\n";
    }
}
