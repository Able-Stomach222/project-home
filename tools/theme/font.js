// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 the project HOME authors
/* a font file -> the theme's glyph sheets, in the browser (the same rules as u2font.py; the constants come from ui/ui2_font.h through build_artifact.py, so there is one source of truth).
   Reads the font's own tables (cmap for which characters it has, name for its licence text, OS/2 fsType for its embedding flag) and draws every character at native pixels with canvas. */
const U2F={C:/*FONTCONST*/null,LABELS:/*LABELS*/[]};   // LABELS: [text, 'small'|'large', box width px] for every fixed label of the player (tools/theme/gen_labels.sh)
const FIRST=[32,160];   // page a = 32..127, page b = 160..255 (96 cells each)
U2F.cells=()=>U2F.C.cols*U2F.C.rows;
U2F.size=k=>[U2F.C[k][0],U2F.C[k][1]];                       // cell w, h
U2F.pageDim=k=>[U2F.C.cols*U2F.C[k][0],U2F.C.rows*U2F.C[k][1]];
/* sfnt tables: cmap lookup (format 4 and 12), name strings, OS/2 fsType */
U2F.parse=buf=>{const v=new DataView(buf);const tag=o=>String.fromCharCode(v.getUint8(o),v.getUint8(o+1),v.getUint8(o+2),v.getUint8(o+3));
 const sig=v.getUint32(0);if(sig!==0x00010000&&sig!==0x4F54544F&&sig!==0x74727565)throw new Error(sig===0x774F4646||sig===0x774F4632?'WOFF files are not read here: use the .ttf or .otf':sig===0x74746366?'a font collection (.ttc): pick one .ttf out of it':'this is not a TrueType or OpenType font');
 const n=v.getUint16(4),T={};for(let i=0;i<n;i++){const o=12+i*16;T[tag(o)]={o:v.getUint32(o+8),l:v.getUint32(o+12)}}
 const out={family:'',full:'',copyright:'',license:'',licenseUrl:'',fsType:null,has:()=>true};
 if(T['OS/2']&&T['OS/2'].l>=10)out.fsType=v.getUint16(T['OS/2'].o+8);
 if(T.name){const b=T.name.o,cnt=v.getUint16(b+2),so=b+v.getUint16(b+4);
  for(let i=0;i<cnt;i++){const r=b+6+i*12,pid=v.getUint16(r),eid=v.getUint16(r+2),nid=v.getUint16(r+6),len=v.getUint16(r+8),off=v.getUint16(r+10);if(![0,1,3,4,13,14].includes(nid))continue;
   let s='';if(pid===3||pid===0){for(let k=0;k+1<len;k+=2)s+=String.fromCharCode(v.getUint16(so+off+k))}else if(pid===1&&eid===0){for(let k=0;k<len;k++)s+=String.fromCharCode(v.getUint8(so+off+k))}else continue;
   const key={0:'copyright',1:'family',4:'full',13:'license',14:'licenseUrl'}[nid];if(key&&(!out[key]||pid===3))out[key]=s}}
 if(T.cmap){const b=T.cmap.o,cnt=v.getUint16(b+2);let best=null;
  for(let i=0;i<cnt;i++){const r=b+4+i*8,pid=v.getUint16(r),eid=v.getUint16(r+2),off=b+v.getUint32(r+4),fmt=v.getUint16(off),rank=(pid===3&&eid===10)||(pid===0&&eid===4)?3:(pid===3&&eid===1)||(pid===0&&eid>=0&&eid<=3)?2:pid===1?1:0;
   if((fmt===4||fmt===12)&&(!best||rank>best.rank))best={rank,off,fmt}}
  if(best){const o=best.off;
   if(best.fmt===12){const ng=v.getUint32(o+12);out.has=cp=>{for(let g=0;g<ng;g++){const q=o+16+g*12,s=v.getUint32(q),e=v.getUint32(q+4);if(cp>=s&&cp<=e)return v.getUint32(q+8)+cp-s!==0}return false}}
   else{const sc=v.getUint16(o+6)/2,ec=o+14,sc0=ec+sc*2+2,dl=sc0+sc*2,ro=dl+sc*2;
    out.has=cp=>{for(let s=0;s<sc;s++){if(cp<=v.getUint16(ec+s*2)){if(cp<v.getUint16(sc0+s*2))return false;const rr=v.getUint16(ro+s*2),d=v.getInt16(dl+s*2);
      if(rr===0)return((cp+d)&0xFFFF)!==0;const gi=v.getUint16(ro+s*2+rr+(cp-v.getUint16(sc0+s*2))*2);return gi!==0&&((gi+d)&0xFFFF)!==0}}return false}}}}
 return out};
/* the licence a font's own text names, for the picker (never a guess: no match = nothing chosen) */
U2F.guess=t=>{const s=(t.license+' '+t.licenseUrl+' '+t.copyright).toLowerCase();
 if(/open font license|scripts\.sil\.org\/ofl|openfontlicense|\bofl\b/.test(s))return'OFL-1.1';if(/apache license|apache\.org\/licenses/.test(s))return'Apache-2.0';if(/\bcc0\b|public domain/.test(s))return'CC0';return''};
U2F.restricted=t=>t.fsType!==null&&(t.fsType&0x0002)!==0;   // "restricted licence embedding": the font itself says do not embed
/* draw every character of one sheet at one size. info = U2F.parse(...), fam = the loaded FontFace family. -> {pages:{a:Uint8Array,b:Uint8Array} (alpha), base, space, bad:[chars], missing:[chars]} */
U2F.bake=(info,fam,k,px,crisp)=>{const[cw,ch]=U2F.size(k),W=cw*3,H=ch*3,cv=document.createElement('canvas');cv.width=W;cv.height=H;const g=cv.getContext('2d',{willReadFrequently:true});
 g.font=px+'px "'+fam+'"';g.textBaseline='alphabetic';g.fillStyle='#fff';const m=g.measureText('Hxg'),asc0=Math.round(m.fontBoundingBoxAscent||px*.8),desc0=Math.round(m.fontBoundingBoxDescent||px*.2);
 const glyphs={},missing=[];let A=0,D=0;
 for(const pg of[0,1])for(let i=0;i<U2F.cells();i++){const c=FIRST[pg]+i;if(c===127||c===32||c===160)continue;if(!info.has(c)){missing.push(String.fromCharCode(c));continue}
  g.clearRect(0,0,W,H);g.fillText(String.fromCharCode(c),cw,ch*2);const d=g.getImageData(0,0,W,H).data;let x0=W,y0=H,x1=-1,y1=-1;
  for(let y=0;y<H;y++)for(let x=0;x<W;x++){const a=d[(y*W+x)*4+3];if(crisp?a>127:a>0){if(x<x0)x0=x;if(x>x1)x1=x;if(y<y0)y0=y;if(y>y1)y1=y}}
  if(x1<0)continue;const bw=x1-x0+1,bh=y1-y0+1,a8=new Uint8Array(bw*bh);for(let y=0;y<bh;y++)for(let x=0;x<bw;x++){const a=d[((y0+y)*W+x0+x)*4+3];a8[y*bw+x]=crisp?(a>127?255:0):a}
  glyphs[c]={bw,bh,a8,up:ch*2-y0,down:y1+1-ch*2};A=Math.max(A,ch*2-y0);D=Math.max(D,y1+1-ch*2)}
 const base=Math.max(A,Math.min(Math.floor((ch-(asc0+desc0))/2)+asc0,ch-D));
 const pages={a:new Uint8Array(cw*U2F.C.cols*ch*U2F.C.rows),b:new Uint8Array(cw*U2F.C.cols*ch*U2F.C.rows)},PW=cw*U2F.C.cols,bad=[];
 for(const pg of[0,1]){const P=pg?pages.b:pages.a;for(let i=0;i<U2F.cells();i++){const c=FIRST[pg]+i,G=glyphs[c];if(!G)continue;const top=base-G.up;
   if(G.bw>cw||top<0||top+G.bh>ch){bad.push(String.fromCharCode(c));continue}
   const ox=(i%U2F.C.cols)*cw+((cw-G.bw)>>1),oy=Math.floor(i/U2F.C.cols)*ch+top;for(let y=0;y<G.bh;y++)P.set(G.a8.subarray(y*G.bw,(y+1)*G.bw),(oy+y)*PW+ox)}}
 const space=Math.max(1,Math.round(g.measureText(' ').width)+(k==='large'?2:1));
 return{pages,base,space,bad,missing,px}};
/* the biggest size at which every character the font has fits its cell (binary search: fit shrinks as size grows) */
U2F.auto=(info,fam,k,crisp)=>{let lo=6,hi=U2F.size(k)[1];while(lo<hi){const mid=(lo+hi+1)>>1;if(!U2F.bake(info,fam,k,mid,crisp).bad.length)lo=mid;else hi=mid-1}return lo};
/* sheet <-> PNG, so any letter can be repainted in Krita and dropped back */
U2F.toCanvas=(k,a8)=>{const[w,h]=U2F.pageDim(k),c=document.createElement('canvas');c.width=w;c.height=h;const x=c.getContext('2d'),im=x.createImageData(w,h);for(let i=0;i<w*h;i++){im.data[i*4]=im.data[i*4+1]=im.data[i*4+2]=255;im.data[i*4+3]=a8[i]}x.putImageData(im,0,0);return c};
U2F.fromImage=(img,k)=>{const[w,h]=U2F.pageDim(k);if(img.width!==w||img.height!==h)return null;const c=document.createElement('canvas');c.width=w;c.height=h;const x=c.getContext('2d',{willReadFrequently:true});x.drawImage(img,0,0);const d=x.getImageData(0,0,w,h).data,o=new Uint8Array(w*h);
 let opaque=true;for(let i=3;i<d.length;i+=4)if(d[i]<250){opaque=false;break}
 for(let i=0;i<w*h;i++)o[i]=opaque?Math.round(.299*d[i*4]+.587*d[i*4+1]+.114*d[i*4+2]):d[i*4+3];return o};   // transparent PNG: its alpha is the ink; opaque PNG: its brightness is
/* the files of a baked font: font_s_a.u2i ... and the theme.json block */
U2F.files=F=>{const files={};const t={s:'small',l:'large'};
 for(const k of['small','large']){const S=F[k];if(!S)continue;const[w,h]=U2F.pageDim(k),L=k==='small'?'s':'l';for(const pg of['a','b']){let any=false;for(let i=0;i<S.pages[pg].length;i++)if(S.pages[pg][i]){any=true;break}if(any)files['font_'+L+'_'+pg+'.u2i']=U2.a8(w,h,S.pages[pg])}}
 return files};
U2F.block=F=>{const b={license:F.license||'',name:F.name||''};if(F.crisp)b.crisp=1;for(const k of['small','large'])if(F[k])b[k]={base:F[k].base,space:F[k].space};return b};

/* How wide the player will draw a text with these baked letters: the same arithmetic as ui2_font.c (ink width + gap per letter, digits tabular, a space as measured, squeeze rounded per letter) */
U2F.metrics=(k,S)=>{const[cw,ch]=U2F.size(k),PW=cw*U2F.C.cols,M={adv:{},space:S.space,gap:k==='large'?2:1,dw:0};
 for(const[pg,P]of[[0,S.pages.a],[1,S.pages.b]])for(let i=0;i<U2F.cells();i++){const cx=(i%U2F.C.cols)*cw,cy=Math.floor(i/U2F.C.cols)*ch;let x0=cw,x1=0;
  for(let y=0;y<ch;y++)for(let x=0;x<cw;x++)if(P[(cy+y)*PW+cx+x]){if(x<x0)x0=x;if(x+1>x1)x1=x+1}
  if(x1>x0)M.adv[FIRST[pg]+i]=x1-x0}
 for(let d=48;d<58;d++)if(M.adv[d]>M.dw)M.dw=M.adv[d];return M};
U2F.width=(M,text,pct)=>{const sq=v=>pct===100?v:Math.floor((v*pct+50)/100);let w=0;
 for(const ch of text){const c=ch.codePointAt(0),a=M.adv[c];if(c===32||c===160)w+=sq(M.space);else if(a===undefined)w+=sq(Math.round(M.dw||8)+M.gap);else if(c>=48&&c<=57)w+=sq(M.dw+M.gap);else w+=sq(a+M.gap)}return w};
/* which fixed labels fit, and at what squeeze: {squeezed:[[text,pct]], scroll:[text], worst:lowest pct used} (a pixel font is never squeezed) */
U2F.fit=(k,S,crisp)=>{const M=U2F.metrics(k,S),steps=crisp?[100]:[100,90,80,70],r={squeezed:[],scroll:[],worst:100};
 for(const[t,kind,box]of U2F.LABELS){if(kind!==k)continue;let ok=0;for(const p of steps)if(U2F.width(M,t,p)<=box){ok=p;break}
  if(!ok)r.scroll.push(t);else if(ok<100){r.squeezed.push([t,ok]);r.worst=Math.min(r.worst,ok)}}return r};
/* the largest size at which every fixed label fits without going below minPct squeeze: first try 100 (nothing squeezed), then 90, 80, 70; else the smallest size that still has every letter fit its cell */
U2F.autoFit=(info,fam,k,crisp)=>{const hi=U2F.size(k)[1],cache={};const get=px=>cache[px]||(cache[px]=(()=>{const b=U2F.bake(info,fam,k,px,crisp);b.fit=U2F.fit(k,b,crisp);return b})());
 for(const lim of crisp?[100]:[100,90,80,70])for(let px=hi;px>=8;px--){const b=get(px);if(b.bad.length)continue;if(!b.fit.scroll.length&&b.fit.worst>=lim)return b}
 for(let px=hi;px>=8;px--){const b=get(px);if(!b.bad.length)return b}return get(8)};
