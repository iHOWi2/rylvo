#pragma once
namespace rylvo::shaders {
constexpr auto mesh = R"glsl(
layout(location=0) in vec3 position;
layout(location=1) in vec3 color;
uniform vec3 eye;
uniform vec2 rotation;
uniform float aspect, mirror, sun;
out vec3 tint;
out float height;
void main(){
  vec3 p=position-eye;
  float x=dot(p.xz,rotation);
  float d=dot(p.xz,vec2(rotation.y,-rotation.x));
  gl_Position=vec4(x*1.95/aspect,(position.y*mirror-eye.y)*1.95+0.16*d,1.0004*d-0.12,d);
  float fog=1.-exp(-max(d-9.,0.)*.009*exp(-position.y*.035));
  float warmth=exp(-abs(p.x/max(1.,-p.z)-sun)*3.);
  vec3 mist=mix(vec3(.89,.52,.54),vec3(1.,.78,.47),warmth);
  tint=mix(color,mist,fog)+vec3(.11,.05,.02)*warmth*smoothstep(12.,45.,d);
  height=position.y;
}
)glsl";
constexpr auto surface = R"glsl(
in vec3 tint;
in float height;
out vec4 pixel;
void main(){
  if(height<0.) discard;
  pixel=vec4(tint,1.);
}
)glsl";
constexpr auto fullscreen = R"glsl(
out vec2 uv;
void main(){
  uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
  gl_Position=vec4(uv*2.-1.,0.,1.);
}
)glsl";
constexpr auto sky = R"glsl(
in vec2 uv;
uniform sampler2D reflection;
uniform float aspect, sun, time;
uniform vec2 rotation;
out vec4 pixel;
float hash(vec2 p){
  vec3 q=fract(p.xyx*vec3(.1031,.1030,.0973));
  q+=dot(q,q.yzx+33.33);
  return fract((q.x+q.y)*q.z);
}
float noise(vec2 p){
  vec2 i=floor(p),f=fract(p);
  f=f*f*(3.-2.*f);
  return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),mix(hash(i+vec2(0,1)),hash(i+vec2(1)),f.x),f.y);
}
vec3 atmosphere(vec2 p){
  float h=abs(p.y);
  vec3 col=mix(vec3(1.,.75,.49),vec3(.98,.47,.46),smoothstep(.02,.21,h));
  col=mix(col,vec3(.14,.19,.43),smoothstep(.11,.47,h));
  vec2 q=vec2(p.x*7.+time*.018,h*46.);
  float cloud=noise(q)*.65+noise(q*2.1)*.23+noise(q*5.)*.12;
  col=mix(col,vec3(.97,.65,.64),smoothstep(.52,.83,cloud)*.52);
  float d=length(vec2(p.x,h)-vec2(0.,.127));
  col+=vec3(1.,.58,.17)*(.53*exp(-d*5.5)+.51*exp(-d*24.));
  return mix(col,vec3(1.,1.,.87),1.-smoothstep(.041,.043,d));
}
void main(){
  vec2 p=(uv*2.-vec2(1.,1.16))*vec2(aspect,1.)/1.95;
  vec2 dir=normalize(vec2(p.x*rotation.x+rotation.y,rotation.x-p.x*rotation.y));
  vec2 light=normalize(vec2(sun,1.));
  p.x=length(dir-light)*(dir.x*light.y<dir.y*light.x ? -1. : 1.);
  vec3 col;
  if(p.y<0.){
    float depth=-p.y;
    vec2 q=uv*vec2(29.,360.)/(.32+depth);
    float ripple=noise(q+vec2(time*.31,time*.75))-.5;
    float wave=noise(q*.42-vec2(time*.11,time*.5))-.5;
    vec2 offset=vec2(wave*.056,(ripple+wave)*.086)*(.09+depth);
    vec4 reflected=texture(reflection,uv+offset);
    vec3 water=atmosphere(p+offset*1.4);
    water=water*(1.-reflected.a)+reflected.rgb;
    col=mix(water,vec3(.026,.14,.22),smoothstep(0.,.65,depth)*.85+.12);
    col+=vec3(.04,.12,.16)*(wave+ripple);
    float glint=exp(-abs(p.x+wave*.18)*16.)*smoothstep(.03,.5,ripple+wave);
    col+=vec3(1.,.72,.32)*glint*(1.-reflected.a);
  }else col=atmosphere(p);
  col*=1.-.30*dot(uv-.5,uv-.5);
  pixel=vec4(col+(hash(gl_FragCoord.xy)-.5)*.009,1.);
}
)glsl";
} // namespace rylvo::shaders
