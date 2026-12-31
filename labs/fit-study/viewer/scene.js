// The local study contains GLBs exported by Zerix. All transforms here are for display.
import {
  AmbientLight, Color, DirectionalLight, DoubleSide, HemisphereLight, Matrix4, MeshStandardMaterial,
  OrthographicCamera, PMREMGenerator, Scene, Vector3, WebGLRenderer, SRGBColorSpace
} from "three";
import { GLTFLoader } from "three/addons/loaders/GLTFLoader.js";
import { OrbitControls } from "three/addons/controls/OrbitControls.js";
import { RoomEnvironment } from "three/addons/environments/RoomEnvironment.js";

const el=id=>document.getElementById(id);
const canvas=el("viewport"), root=el("stage"), scene=new Scene();
const camera=new OrthographicCamera(-1,1,1,-1,.0001,2);
const controls=new OrbitControls(camera,canvas);
controls.enablePan=false;
controls.minZoom=.42;
controls.maxZoom=6;
controls.zoomSpeed=.8;
const models=JSON.parse(el("models").textContent);
const cache=new Map();
let model, selection, part="assembly", explode=0, renderer, drawFallback, frame=0;
const paints=[
  [0xe3eaf3,.71,.24], [0x197e93,.55,.31], [0xf49338,.52,.24], [0x738aa2,.73,.32]
].map(([color,metalness,roughness])=>new MeshStandardMaterial({color,metalness,roughness,side:DoubleSide}));

// A CPU mode keeps the actual meshes visible on machines with WebGL disabled.
// The orthographic projection permits linear depth interpolation in screen space.
// Reuse both buffers so orbiting does not allocate a new frame per pointer event.
function software(ctx){
  const m=new Matrix4(),a=new Vector3(),b=new Vector3(),c=new Vector3();
  const normal=new Vector3(),edge=new Vector3(),light=new Color();
  const key=new Vector3(-.25,.78,.57).normalize();
  let pixels,depth;
  return ()=>{
    const w=canvas.width,h=canvas.height;
    if(!pixels||pixels.width!==w||pixels.height!==h){
      pixels=ctx.createImageData(w,h);
      depth=new Float32Array(w*h);
    }
    const rgba=pixels.data;
    rgba.fill(0);depth.fill(Infinity);
    camera.updateMatrixWorld();scene.updateMatrixWorld();
    m.multiplyMatrices(camera.projectionMatrix,camera.matrixWorldInverse);
    model.traverseVisible(mesh=>{
      if(!mesh.isMesh)return;
      const pos=mesh.geometry.attributes.position,index=mesh.geometry.index;
      const get=(dst,i)=>dst.fromBufferAttribute(pos,index?index.getX(i):i).applyMatrix4(mesh.matrixWorld);
      for(let i=0;i<(index?index.count:pos.count);i+=3){
        get(a,i);get(b,i+1);get(c,i+2);
        normal.subVectors(c,b).cross(edge.subVectors(a,b)).normalize();
        a.applyMatrix4(m);b.applyMatrix4(m);c.applyMatrix4(m);
        const ax=(1+a.x)*w/2-.5,ay=(1-a.y)*h/2-.5;
        const bx=(1+b.x)*w/2-.5,by=(1-b.y)*h/2-.5;
        const cx=(1+c.x)*w/2-.5,cy=(1-c.y)*h/2-.5;
        const ux=bx-ax,uy=by-ay,vx=cx-ax,vy=cy-ay;
        const area=ux*vy-uy*vx;
        if(area>=-1e-10)continue;
        const x0=Math.max(0,Math.ceil(Math.min(ax,bx,cx)));
        const x1=Math.min(w-1,Math.floor(Math.max(ax,bx,cx)));
        const y0=Math.max(0,Math.ceil(Math.min(ay,by,cy)));
        const y1=Math.min(h-1,Math.floor(Math.max(ay,by,cy)));
        const value=.38+.84*Math.max(0,normal.dot(key))+.19*Math.max(0,-normal.z);
        light.copy(mesh.material.color).multiplyScalar(value).convertLinearToSRGB();
        const dzB=b.z-a.z,dzC=c.z-a.z;
        for(let y=y0;y<=y1;y++){
          const dy=y-ay;
          for(let x=x0;x<=x1;x++){
            const dx=x-ax;
            const u=(dx*vy-dy*vx)/area,v=(dy*ux-dx*uy)/area;
            if(u < -1e-8||v < -1e-8||u+v>1.00000001)continue;
            const z=a.z+u*dzB+v*dzC,p=y*w+x;
            if(z>=depth[p])continue;
            depth[p]=z;
            rgba[p*4]=255*light.r;rgba[p*4+1]=255*light.g;rgba[p*4+2]=255*light.b;rgba[p*4+3]=255;
          }
        }
      }
    });
    ctx.putImageData(pixels,0,0);
  };
}
const gl=canvas.getContext("webgl2",{alpha:true,antialias:true});
if(gl){
  renderer=new WebGLRenderer({canvas,context:gl,alpha:true,antialias:true});
  renderer.outputColorSpace=SRGBColorSpace;
  const env=new RoomEnvironment(),generator=new PMREMGenerator(renderer);
  scene.environment=generator.fromScene(env,.04).texture;
  scene.environmentIntensity=.83; env.dispose();generator.dispose();
  const key=new DirectionalLight(0xfff0db,1.45),rim=new DirectionalLight(0xa6eaff,1.65);
  key.position.set(-1,2,2);rim.position.set(1,1,-2);
  scene.add(key,rim,new HemisphereLight(0xf1fbff,0x203545,.84),new AmbientLight(0x82a8b8,.22));
}else drawFallback=software(canvas.getContext("2d"));
canvas.dataset.engine=gl?"webgl2":"cpu";
function draw(){
  if(frame)return;
  frame=requestAnimationFrame(()=>{
    frame=0;
    if(!model||!root.clientWidth||!root.clientHeight)return;
    if(renderer)renderer.render(scene,camera);else drawFallback();
    canvas.dataset.rendered=String(selection);
  });
}
function frameModel(){
  const view=root.clientWidth/Math.max(1,root.clientHeight);
  const height=Math.max(.119/view,.103+explode*.086);
  camera.top=height/2;camera.bottom=-height/2;
  camera.left=-view*height/2;camera.right=-camera.left;
  camera.updateProjectionMatrix();draw();
}
function resize(){
  const w=root.clientWidth,h=root.clientHeight;
  if(!w||!h)return;
  const ratio=Math.min(2,window.devicePixelRatio||1);
  if(renderer){renderer.setPixelRatio(ratio);renderer.setSize(w,h,false);}
  else{canvas.width=w*ratio;canvas.height=h*ratio;}
  frameModel();
}
function pose(){
  if(!model)return;
  for(const node of model.children){
    const {role,y}=node.userData;
    node.visible=part==="assembly"||role===Number(part);
    node.position.y=y+explode*[.071,0,.019,-.029][role];
  }
  const center=part==="assembly"?.016+.019*explode:part==="0"?.021333+explode*.071:.016;
  camera.position.y+=center-controls.target.y;
  controls.target.y=center;controls.update();frameModel();draw();
}
function reset(){
  camera.position.set(.13,.135,-.19);
  controls.target.set(0,.016,0);camera.zoom=1;
  camera.updateProjectionMatrix();
  controls.update();pose();draw();
}
async function load(id){
  const raw=Uint8Array.from(atob(models[id]),c=>c.charCodeAt(0));
  const result=await new GLTFLoader().parseAsync(raw.buffer,"");
  const group=result.scene;
  if(group.children.length!==9)throw new Error("Unexpected assembly");
  for(const node of group.children){
    const name=node.userData.name||node.name;
    const role=/shaft/i.test(name)?0:/housing/i.test(name)?1:/washer/i.test(name)?2:3;
    node.userData={role,y:node.position.y};
    node.material=paints[role];
  }
  return group;
}
async function select(id){
  if(!(id in models))return;
  selection=id;
  el("error").hidden=true;
  if(!cache.has(id))cache.set(id,load(id));
  try{
    const next=await cache.get(id);
    if(selection!==id)return;
    if(model)scene.remove(model);
    model=next;
    scene.add(model);pose();
    el("loading").hidden=true;
  }catch(e){
    if(selection!==id)return;
    el("error").hidden=false;
    el("loading").hidden=true;
    if(model)scene.remove(model);
    model=null;
    console.error(e);
  }
}
function spread(v){
  explode=v/100;el("explode").value=v;
  el("percent").textContent=new Intl.NumberFormat("fa-IR").format(v)+"٪";pose();
}
el("explode").addEventListener("input",e=>spread(+e.target.value));
el("parts").addEventListener("change",e=>{part=e.target.value;pose()});
el("home").onclick=()=>{part=el("parts").value="assembly";spread(0);reset()};
canvas.addEventListener("keydown",event=>{
  if(!["ArrowLeft","ArrowRight","ArrowUp","ArrowDown","+","-","Home"].includes(event.key))return;
  event.preventDefault();
  if(event.key==="Home"){reset();return;}
  if(event.key==="+"||event.key==="-"){
    camera.zoom=Math.min(6,Math.max(.42,camera.zoom*(event.key==="+"?1.12:1/1.12)));
    camera.updateProjectionMatrix();
  }else{
    const dx=(event.key==="ArrowLeft"?1:event.key==="ArrowRight"?-1:0)*.15;
    const dy=(event.key==="ArrowUp"?1:event.key==="ArrowDown"?-1:0)*.15;
    const v=camera.position.clone().sub(controls.target);
    v.applyAxisAngle(camera.up,dx);
    v.applyAxisAngle(new Vector3().crossVectors(v,camera.up).normalize(),dy);
    camera.position.copy(controls.target).add(v);
  }
  controls.update();draw();
});
controls.addEventListener("change",draw);
new ResizeObserver(resize).observe(root);reset();resize();
window.addEventListener("zerix-design",e=>select(e.detail));
select(Number(root.dataset.index));
