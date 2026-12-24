import * as T from 'three';
const NOISE = `
float h21(vec2 p){p=fract(p*vec2(123.34,456.21));p+=dot(p,p+45.32);return fract(p.x*p.y);}
float vn(vec2 p){vec2 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);return mix(mix(h21(i),h21(i+vec2(1,0)),f.x),mix(h21(i+vec2(0,1)),h21(i+vec2(1,1)),f.x),f.y);}
float fbm(vec2 p){return vn(p)*.5+vn(p*2.03+7.1)*.3+vn(p*4.1+3.7)*.2;}`;
// Moves a surface towards the camera without changing where it appears, so roads win over the coarse far terrain.
const PULL = `#include <project_vertex>
float pd=length(mvPosition.xyz); mvPosition.xyz*=1.-clamp((pd-14.)*.015,0.,7.)/max(pd,1.); gl_Position=projectionMatrix*mvPosition;`;
function mat(opts, { attr = '', vary = '', vert = '', frag = '', rough = '', pull = false, uniforms = {} }) {
  const m = new T.MeshStandardMaterial(opts);
  m.onBeforeCompile = s => {
    Object.assign(s.uniforms, uniforms);
    s.vertexShader = attr + vary + s.vertexShader.replace('#include <begin_vertex>', '#include <begin_vertex>\n' + vert);
    if (pull) s.vertexShader = s.vertexShader.replace('#include <project_vertex>', PULL);
    s.fragmentShader = NOISE + vary + Object.keys(uniforms).map(u => `uniform float ${u};`).join('') + s.fragmentShader
      .replace('#include <color_fragment>', '#include <color_fragment>\n' + frag)
      .replace('#include <roughnessmap_fragment>', '#include <roughnessmap_fragment>\n' + rough);
  };
  m.customProgramCacheKey = () => vert + frag + rough + pull;
  return m;
}
export const time = { value: 0 };
const W = 'varying vec3 vW; varying float vUp;';
export const terrain = mat({ vertexColors: true, roughness: 1, metalness: 0 }, {
  vary: W, vert: 'vW=(modelMatrix*vec4(position,1.)).xyz; vUp=normal.y;',
  frag: `float dc=length(vW-cameraPosition);
  float big=fbm(vW.xz*.006), mid=fbm(vW.xz*.06), fine=mix(fbm(vW.xz*1.7),.5,smoothstep(60.,260.,dc));
  diffuseColor.rgb*=.62+.32*big+.26*mid+.24*fine;
  float slope=1.-vUp, rk=smoothstep(.24,.46,slope+(mid-.5)*.16);
  float strata=fbm(vec2(vW.y*.09+mid*2.,(vW.x+vW.z)*.012));
  vec3 rock=mix(vec3(.30,.285,.27),vec3(.60,.545,.49),strata);
  diffuseColor.rgb=mix(diffuseColor.rgb,rock,rk*smoothstep(500.,1500.,vW.y+mid*300.)*.9+rk*.1);
  float sn=smoothstep(2550.,2950.,vW.y+big*350.-slope*900.); diffuseColor.rgb=mix(diffuseColor.rgb,vec3(.86,.89,.94),sn);`,
});
// aR = metres across, metres along, half width, surface type
export const road = mat({ roughness: .92, metalness: 0 }, {
  attr: 'attribute vec4 aR;', vary: 'varying vec4 vR; varying vec3 vW;', vert: 'vR=aR; vW=(modelMatrix*vec4(position,1.)).xyz;', pull: true,
  frag: `float x=vR.x,s=vR.y,hw=vR.z,ty=floor(vR.w+.5); float aa=fwidth(x)+.001, as=fwidth(s)+.001;
  float g=fbm(vW.xz*.35), gr=mix(vn(vW.xz*14.),.5,smoothstep(.02,.3,aa));
  vec3 asp=vec3(.115,.118,.125)*(.78+.3*g+.28*gr);
  #define LN(c,w) (1.-smoothstep(w,w+aa,abs(x-(c))))*min(1.,w*2./aa+.15)
  if(ty<.5){ float l=LN(hw-.45,.09)+LN(-hw+.45,.09)+LN(0.,.08)*step(fract(s/12.),.38); asp=mix(asp,vec3(.82),clamp(l,0.,1.)*.9); }
  else if(ty<1.5){ float l=LN(hw-.3,.06)+LN(-hw+.3,.06)+LN(0.,.06)*step(fract(s/9.),.4); asp=mix(asp,vec3(.78),clamp(l,0.,1.)*.8); }
  else if(ty<2.5){ asp*=1.12; asp=mix(asp,vec3(.34,.33,.31),smoothstep(hw-.35,hw-.25,abs(x))); }
  else if(ty<3.5){ vec2 q=vec2(x,s)*2.2; q.x+=.5*floor(q.y); vec2 f=abs(fract(q)-.5); float j=smoothstep(.40,.48,max(f.x,f.y)); float d=smoothstep(.05,.25,aa);
    asp=vec3(.46,.40,.36)*(.75+.4*mix(h21(floor(q)),.5,d))*(1.-.35*mix(j,.2,d)); }
  else if(ty<4.5){ float rl=1.-smoothstep(.04,.04+aa,abs(abs(x)-.72)); float sl=step(abs(x),1.25)*step(fract(s/.62),.42); float d=smoothstep(.1,.5,as);
    asp=vec3(.33,.30,.28)*(.6+.8*gr); asp=mix(asp,vec3(.36,.33,.30),mix(sl,.3,d)); asp=mix(asp,vec3(.62,.60,.60),rl*min(1.,.1/aa)); }
  else asp=vec3(.50,.49,.47)*(.8+.35*g);
  diffuseColor.rgb=asp;`,
});
road.side = T.DoubleSide;
export const water = mat({ color: 0x2f6f72, roughness: .12, metalness: .15 }, {
  vary: 'varying vec3 vW;', vert: 'vW=(modelMatrix*vec4(position,1.)).xyz;', pull: true, uniforms: { uT: time },
  frag: `float wv=fbm(vW.xz*.22+vec2(uT*.5,uT*.3))+fbm(vW.xz*.6-vec2(uT*.4,-uT*.6))*.5; diffuseColor.rgb*=.6+.6*wv; diffuseColor.rgb+=smoothstep(1.02,1.2,wv)*.25;`,
  rough: 'roughnessFactor=.08+.3*wv*.5;',
});
water.side = T.DoubleSide;
// aF = metres along wall, metres up, wall height, kind (0 house, 1 commercial, 3 timber, 4 roof tiles, 5 plain)
export const building = mat({ vertexColors: true, roughness: .9, metalness: 0, side: T.DoubleSide }, {
  attr: 'attribute vec4 aF;', vary: 'varying vec4 vF; varying vec3 vW;', vert: 'vF=aF; vW=(modelMatrix*vec4(position,1.)).xyz;',
  frag: `float k=floor(vF.w+.5), u=vF.x, v=vF.y, H=vF.z, aw=max(fwidth(u),fwidth(v)), far=smoothstep(.35,1.6,aw), glass=0.;
  float st=fbm(vec2(u,v)*.7+vW.xz*.05); diffuseColor.rgb*=.84+.26*st;
  if(k<1.5){ float fh=k<.5?2.9:3.6, sp=k<.5?2.7:3.2; float fl=floor((v-.35)/fh); vec2 c=vec2((fract(u/sp)-.5)*sp,mod(v-.35,fh)-fh*.52);
    float in1=step(.35,v)*step((fl+1.)*fh+.1,H+.35); vec2 hs=k<.5?vec2(.48,.68):vec2(1.25,.85);
    if(k<.5&&fl<.5&&h21(vec2(floor(u/sp),floor(vW.x*.02)))>.78){ hs=vec2(.6,1.1); c.y+=.28; }
    vec2 a=abs(c); float win=in1*(1.-smoothstep(hs.x,hs.x+aw,a.x))*(1.-smoothstep(hs.y,hs.y+aw,a.y));
    float fr=in1*(1.-smoothstep(hs.x+.13,hs.x+.13+aw,a.x))*(1.-smoothstep(hs.y+.13,hs.y+.13+aw,a.y));
    float bar=k<.5?1.-smoothstep(.03,.03+aw,min(a.x,abs(c.y-.2))):0.;
    vec3 wallc=diffuseColor.rgb; float id=h21(vec2(floor(u/sp)*7.3+fl,floor(vW.x*.1)));
    if(k<.5){ float sh=in1*step(hs.x+.1,a.x)*(1.-smoothstep(hs.x+.55,hs.x+.55+aw,a.x))*(1.-smoothstep(hs.y+.05,hs.y+.05+aw,a.y));
      vec3 sc=fract(H*3.7)>.5?vec3(.13,.24,.17):vec3(.27,.16,.09); wallc=mix(wallc,sc*(.8+.3*step(.5,fract(v*7.))),sh*step(.35,fract(H*1.9))*(1.-far)); }
    wallc=mix(wallc,vec3(.80,.78,.73),fr*(1.-far)); vec3 gl=mix(vec3(.05,.07,.09),vec3(.20,.25,.30),id); wallc=mix(wallc,mix(gl,vec3(.7),bar),win*(1.-far*.35));
    glass=win*(1.-bar); wallc*=mix(.72,1.,smoothstep(0.,.8,v)); diffuseColor.rgb=wallc; }
  else if(k<3.5){ diffuseColor.rgb*=.72+.38*mix(h21(vec2(floor(u*5.),3.)),.5,far); }
  else if(k<4.5){ float r=fract(v*3.2), cx=fract(u*4.+.5*floor(v*3.2)); diffuseColor.rgb*=mix((.7+.4*r)*(.85+.25*h21(vec2(floor(u*4.),floor(v*3.2))))*(.9+.15*sin(cx*6.28)),.97,far); }`,
  rough: 'roughnessFactor=mix(roughnessFactor,.12,glass);',
});
export const foliage = new T.MeshStandardMaterial({ vertexColors: true, roughness: 1, flatShading: true });
