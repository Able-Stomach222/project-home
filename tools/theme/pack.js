// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 the project HOME authors
/* the packer in the browser: a cut sheet piece -> the player's .u2i files (the same rules as u2pack.py, written without the atlas: every piece is its own file, which the player reads too) */
const U2={};
const clamp01=x=>x<0?0:x>1?1:x;
U2.fromCanvas=c=>{const id=c.getContext('2d',{willReadFrequently:true}).getImageData(0,0,c.width,c.height);return{w:c.width,h:c.height,d:id.data}};
U2.crop=(im,x0,y0,x1,y1)=>{const w=x1-x0,h=y1-y0,d=new Uint8ClampedArray(w*h*4);for(let y=0;y<h;y++)d.set(im.d.subarray(((y0+y)*im.w+x0)*4,((y0+y)*im.w+x0+w)*4),y*w*4);return{w,h,d}};
U2.box=(im,tw,th)=>{const{w,h,d}=im,P=new Float32Array(w*h*4);
 for(let i=0;i<w*h;i++){const a=d[i*4+3]/255;P[i*4]=d[i*4]*a;P[i*4+1]=d[i*4+1]*a;P[i*4+2]=d[i*4+2]*a;P[i*4+3]=d[i*4+3]}
 const sx=w/tw,sy=h/th,T=new Float32Array(tw*h*4);
 for(let x=0;x<tw;x++){const a=x*sx,b=(x+1)*sx;for(let i=Math.floor(a);i<Math.ceil(b)&&i<w;i++){const wt=(Math.min(b,i+1)-Math.max(a,i))/sx;for(let y=0;y<h;y++){const s=(y*w+i)*4,t=(y*tw+x)*4;T[t]+=P[s]*wt;T[t+1]+=P[s+1]*wt;T[t+2]+=P[s+2]*wt;T[t+3]+=P[s+3]*wt}}}
 const o=new Uint8ClampedArray(tw*th*4);
 for(let y=0;y<th;y++){const a=y*sy,b=(y+1)*sy;const acc=new Float32Array(tw*4);for(let j=Math.floor(a);j<Math.ceil(b)&&j<h;j++){const wt=(Math.min(b,j+1)-Math.max(a,j))/sy;for(let x=0;x<tw*4;x++)acc[x]+=T[j*tw*4+x]*wt}
  for(let x=0;x<tw;x++){const A=acc[x*4+3],t=(y*tw+x)*4;if(A<=0){continue}const k=255/A;o[t]=acc[x*4]*k;o[t+1]=acc[x*4+1]*k;o[t+2]=acc[x*4+2]*k;o[t+3]=A}}
 return{w:tw,h:th,d:o}};
U2.fit=(im,tw,th)=>{if(im.w===tw&&im.h===th)return im;if(im.w>=tw&&im.h>=th)return U2.box(im,tw,th);
 const c=document.createElement('canvas');c.width=im.w;c.height=im.h;c.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(im.d),im.w,im.h),0,0);
 const o=document.createElement('canvas');o.width=tw;o.height=th;const g=o.getContext('2d',{willReadFrequently:true});g.imageSmoothingQuality='high';g.drawImage(c,0,0,tw,th);return U2.fromCanvas(o)};
U2.bbox=(im,thr)=>{let x0=1e9,y0=1e9,x1=-1,y1=-1;for(let y=0;y<im.h;y++)for(let x=0;x<im.w;x++)if(im.d[(y*im.w+x)*4+3]>thr){if(x<x0)x0=x;if(x>x1)x1=x;if(y<y0)y0=y;if(y>y1)y1=y}return x1<0?null:[x0,y0,x1+1,y1+1]};
U2.empty=im=>{for(let i=3;i<im.d.length;i+=4)if(im.d[i]>=8)return false;return true};
U2.enc=(w,h,f,slice,b10,b11,pay)=>{const o=new Uint8Array(12+pay.length),v=new DataView(o.buffer);o.set([85,50,73,77]);v.setUint16(4,w,true);v.setUint16(6,h,true);v.setUint8(8,f);v.setUint8(9,slice);if(slice===255){v.setInt8(10,b10);v.setInt8(11,b11)}else{v.setUint8(10,b10);v.setUint8(11,b11)}o.set(pay,12);return o};
U2.argb=(im,slice=0,b10=0,b11=0)=>{const n=im.w*im.h,p=new Uint8Array(n*4);for(let i=0;i<n;i++){p[i*4]=im.d[i*4+2];p[i*4+1]=im.d[i*4+1];p[i*4+2]=im.d[i*4];p[i*4+3]=im.d[i*4+3]}return U2.enc(im.w,im.h,1,slice,b10,b11,p)};
U2.rgb565=im=>{const n=im.w*im.h,p=new Uint8Array(n*2);for(let i=0;i<n;i++){const v=((im.d[i*4]>>3)<<11)|((im.d[i*4+1]>>2)<<5)|(im.d[i*4+2]>>3);p[i*2]=v&255;p[i*2+1]=v>>8}return U2.enc(im.w,im.h,0,0,0,0,p)};
U2.a8=(w,h,u8)=>U2.enc(w,h,2,0,0,0,u8);
/* the fill key: same classifier as u2_cut_key in the player */
U2.kw=(r,g,b)=>{const mx=Math.max(r,b),mn=Math.min(r,b);if(mx<8)return[0,mx/255];return[clamp01(((mn-g)/mx-.3)/.5)*clamp01((mn/mx-.6)/.3),mx/255]};
U2.hex=h=>[1,3,5].map(i=>parseInt(h.substr(i,2),16));
U2.backdrop=(im,colours)=>{const n=im.w*im.h;let anyOp=false,minA=255,allKey=true;
 for(let i=0;i<n;i++){const a=im.d[i*4+3];if(a<minA)minA=a;if(a>8){anyOp=true;if(allKey&&U2.kw(im.d[i*4],im.d[i*4+1],im.d[i*4+2])[0]<=.95)allKey=false}}
 if(anyOp&&minA<250&&allKey){const g=new Uint8ClampedArray(n*4);for(let i=0;i<n;i++){const L=U2.kw(im.d[i*4],im.d[i*4+1],im.d[i*4+2])[1],v=Math.floor(im.d[i*4+3]*L);g[i*4]=g[i*4+1]=g[i*4+2]=v;g[i*4+3]=255}
  const r=U2.fit({w:im.w,h:im.h,d:g},360,360),o=new Uint8Array(360*360);for(let i=0;i<o.length;i++)o[i]=r.d[i*4];return U2.a8(360,360,o)}
 const bg=U2.hex(colours.bg||'#000000'),f=new Uint8ClampedArray(n*4);
 for(let i=0;i<n;i++){const a=im.d[i*4+3]/255;for(let j=0;j<3;j++)f[i*4+j]=im.d[i*4+j]*a+bg[j]*(1-a);f[i*4+3]=255}
 return U2.rgb565(U2.fit({w:im.w,h:im.h,d:f},360,360))};
U2.midVaries=(im,s)=>{const{w,h,d}=im,diff=(i,k)=>{const aa=d[i*4+3],ab=d[k*4+3];if(aa<4&&ab<4)return false;return Math.abs(d[i*4]-d[k*4])>6||Math.abs(d[i*4+1]-d[k*4+1])>6||Math.abs(d[i*4+2]-d[k*4+2])>6||Math.abs(aa-ab)>6};
 let vx=false,vy=false;for(let y=0;y<h&&!vx;y++)for(let x=s+1;x<w-s;x++)if(diff(y*w+x,y*w+s)){vx=true;break}
 for(let x=0;x<w&&!vy;x++)for(let y=s+1;y<h-s;y++)if(diff(y*w+x,s*w+x)){vy=true;break}return[vx,vy]};
U2.nine=(art,e,mid,cap,sc)=>{sc=sc||1;const w=e.w,h=e.h,s=e.slice;art=U2.fit(art,w,h);if(w-2*s<1||h-2*s<1)throw new Error(e.id+': corner size '+s+' is too big for '+w+'x'+h);
 const[vx,vy]=U2.midVaries(art,s);let mw=vx?Math.max(mid,Math.floor((w-2*s)*sc)):Math.min(w-2*s,mid),mh=vy?Math.max(mid,Math.floor((h-2*s)*sc)):Math.min(h-2*s,mid);cap=cap||307136;const mx=(U2.limits&&U2.limits.max_side)||360;mw=Math.min(mw,Math.max(mid,mx-2*s));mh=Math.min(mh,Math.max(mid,mx-2*s));
 while((2*s+mw)*(2*s+mh)*4>cap&&(mw>mid||mh>mid)){if(mw>=mh&&mw>mid)mw=Math.max(mid,mw-8);else if(mh>mid)mh=Math.max(mid,mh-8)}
 const X=[0,s,w-s,w],Y=[0,s,h-s,h],XD=[0,s,s+mw,s+mw+s],YD=[0,s,s+mh,s+mh+s],ow=XD[3],oh=YD[3],out=new Uint8ClampedArray(ow*oh*4);
 for(let j=0;j<3;j++)for(let i=0;i<3;i++){let p=U2.crop(art,X[i],Y[j],X[i+1],Y[j+1]);const dw=XD[i+1]-XD[i],dh=YD[j+1]-YD[j];if(p.w!==dw||p.h!==dh)p=U2.fit(p,dw,dh);
  for(let y=0;y<dh;y++)out.set(p.d.subarray(y*dw*4,(y+1)*dw*4),((YD[j]+y)*ow+XD[i])*4)}
 return{w:ow,h:oh,d:out}};
/* slots: {id: canvas}, E: id->element, order: ids, colours: {role:'#hex'}. -> {files:{path:Uint8Array}, report:[...], filled:[ids], empty:[ids]} */
U2.pack=(slots,E,order,colours,reg,meta)=>{U2.limits=reg.limits;const files={},report=[],filled=[],empty=[],nines={};const mid=2;
 for(const id of order){const e=E[id];if(e.soon)continue;const c=slots[id];if(!c){empty.push(id);continue}const im=U2.fromCanvas(c);if(U2.empty(im)){empty.push(id);continue}
  if(e.kind==='bg')files[e.file]=U2.backdrop(im,colours);
  else if(e.kind==='mask'){const r=U2.fit(im,e.w,e.h);let mn=255;for(let i=3;i<r.d.length;i+=4)if(r.d[i]<mn)mn=r.d[i];const g=new Uint8Array(r.w*r.h);for(let i=0;i<g.length;i++)g[i]=mn<250?r.d[i*4+3]:Math.floor(.299*r.d[i*4]+.587*r.d[i*4+1]+.114*r.d[i*4+2]);files[e.file]=U2.a8(r.w,r.h,g)}
  else if(e.kind==='sprite'){const bx=e.bx,by=e.by;
   if(bx||by){const r=U2.fit(im,e.w+2*bx,e.h+2*by),bb=U2.bbox(r,6);if(!bb){empty.push(id);continue}const cx0=bx+(e.w>>1),cy0=by+(e.h>>1);
    let x0=Math.max(bb[0],cx0-180),y0=Math.max(bb[1],cy0-180);const x1=Math.min(bb[2],cx0+180),y1=Math.min(bb[3],cy0+180);x0-=(x0-bx)&1;y0-=(y0-by)&1;
    const q=U2.crop(r,x0,y0,x1,y1);files[e.file]=U2.argb(q,255,(x0-bx)/2,(y0-by)/2)}
   else files[e.file]=U2.argb(U2.fit(im,e.w,e.h))}
  else if(e.kind==='nine'){let bx=e.bx,c2=im;
   if(bx){const cc=U2.fit(im,e.w+2*bx,e.h+2*bx),bb=U2.bbox(cc,6),ub=bb?Math.max(0,bx-bb[0],bx-bb[1],bb[2]-(e.w+bx),bb[3]-(e.h+bx)):0;c2=U2.crop(cc,bx-ub,bx-ub,e.w+bx+ub,e.h+bx+ub);bx=ub}
   const e2=Object.assign({},e,{w:e.w+2*bx,h:e.h+2*bx,slice:e.slice+bx}),r=U2.nine(c2,e2,mid);nines[id]=[c2,e2,bx];files[e.file]=U2.argb(r,e2.slice,bx,0)}
  else if(e.kind==='preview'){continue}
  filled.push(id)}
 const tot=()=>Object.values(files).reduce((a,b)=>a+b.length,0);
 for(const sc of [.75,.55,.4,.25]){if(tot()<=reg.limits.total_bytes||!Object.keys(nines).length)break;for(const id in nines){const[c2,e2,bx]=nines[id];files[E[id].file]=U2.argb(U2.nine(c2,e2,mid,null,sc),e2.slice,bx,0)}report.push('over the size budget: textured panel middles kept at '+Math.round(sc*100)+'%')}
 const enc=new TextEncoder(),mode=meta.mode||(colours.bg?'fixed':'adaptive'),m={format_version:reg.format,name:meta.name,author:meta.author||'',colors:{mode}};
 if(mode==='fixed')Object.assign(m.colors,colours);
 if(meta.font){Object.assign(files,U2F.files(meta.font));m.font=U2F.block(meta.font);if(meta.font.licenseText)files['FONT-LICENSE.txt']=enc.encode(meta.font.licenseText);if(!meta.font.license)report.push('font with no licence named')}
 files['theme.json']=enc.encode(JSON.stringify(m,null,1));return{files,filled,empty,theme:m}};
