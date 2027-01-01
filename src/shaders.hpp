#pragma once
namespace rylvo::shaders {
constexpr auto lighting = R"glsl(
uniform vec3 eye,camRight,camUp,camForward;
uniform float sun,daylight,focal,murk,waves;
// Weather fog: thickens distance fog and greys its colour.
float murky(float fog,float dist){return murk>0.?1.-(1.-fog)*exp(-max(dist-2.,0.)*murk*.11):fog;}
vec3 murkMist(vec3 mist){return mix(mist,vec3(.70,.73,.77)*(.62+.38*daylight),murk*.75);}
uniform vec2 shadowOrigin;
uniform sampler2DShadow shadowMap;
vec2 foliageUV(vec2 tex){
  float center=(floor(tex.x*4.)+.5)*.25;
  float x=(tex.x-center)*1.24;
  return vec2(center+clamp(x,-.124,.124),tex.y);
}
vec3 lightSpace(vec3 p){
  vec2 projected=p.xz-shadowOrigin+vec2(-sun,1.)*p.y*mix(2.65,.94,daylight);
  return vec3(.5+projected/84.,.75-p.y/64.);
}
float sunlight(vec3 p){
  vec3 q=lightSpace(p);
  q.z-=.00046;
  vec2 edge=abs(q.xy-.5);
  float fade=smoothstep(.414,.495,max(edge.x,edge.y));
  return mix(texture(shadowMap,q),1.,fade);
}
)glsl";
constexpr auto caster = R"glsl(
layout(location=0) in vec3 position;
layout(location=2) in vec2 material;
out vec2 tex;
void main(){
  vec3 p=position;
  tex=material;
  if(tex.x>=0.){
    p.xz+=normalize(vec2(1.,sun))*material.y;
    tex.y=step(1.5,tex.x);
    tex.x-=tex.y*2.;
  }
  gl_Position=vec4(lightSpace(p)*2.-1.,1.);
}
)glsl";
constexpr auto depth = R"glsl(
in vec2 tex;
uniform sampler2D foliage;
void main(){
  if(tex.x>=0. && texture(foliage,foliageUV(tex)).a<.46)discard;
}
)glsl";
constexpr auto mesh = R"glsl(
layout(location=0) in vec3 position;
layout(location=1) in vec3 color;
layout(location=2) in vec2 material;
uniform vec2 rotation;
uniform float aspect, mirror;
out vec3 point;
out mediump vec3 tint, mist;
out vec2 tex;
out mediump float fog;
void main(){
  point=position;
  tex=material;
  if(material.x>=0.){
    point.xz+=rotation*material.y;
    tex.y=step(1.5,material.x);
    tex.x-=tex.y*2.;
  }
  vec3 p=vec3(point.x,point.y*mirror,point.z)-eye;
  float d=dot(p,camForward);
  gl_Position=vec4(dot(p,camRight)*focal/aspect,dot(p,camUp)*focal+0.16*d,1.0004*d-0.12,d);
  float dist=length(p.xz);
  float light=clamp(dot(p.xz/max(.001,dist),normalize(vec2(sun,-1.))),0.,1.);
  light=pow(light,18.);
  float haze=exp(-max(point.y,0.)*.055);
  fog=1.-exp(-max(dist-13.,0.)*(.003+.005*haze)*(.78+.57*light));
  mist=mix(vec3(.63,.71,.81),vec3(1.,.846,.64),light*(.42+.58*haze));
  mist=mix(mist,vec3(.856,.897,.927),daylight);
  fog*=1.-daylight*.083;
  fog=murky(fog,dist);
  mist=murkMist(mist);
  tint=color;
  if(material.x>=0.){
    tint*=mix(.46,1.21,tex.y)*mix(.55,1.,sunlight(point));
  }
  if(material.x == -3.){
    vec3 toSun=normalize(vec3(sun,mix(.37,1.06,daylight),-1.));
    float diffuse=max(dot(color,toSun),0.);
    float skylight=clamp(color.y,0.,1.);
    tint=vec3(.133,.164,.213)*(.48+.74*skylight)+vec3(.64,.46,.28)*diffuse;
    tint=mix(tint,vec3(.215,.23,.245)*(.67+skylight*.43)+vec3(.32,.305,.28)*diffuse,daylight);
  }
}
)glsl";
constexpr auto reflection = R"glsl(
in vec3 point;
in mediump vec3 tint,mist;
in mediump float fog;
in vec2 tex;
uniform sampler2D foliage;
out vec4 pixel;
void main(){
  if(point.y<0.)discard;
  mediump vec3 col=tint;
  if(tex.x>=0.){
    mediump vec4 tree=texture(foliage,foliageUV(tex));
    if(tree.a<.34)discard;
    col=tint*(.15+.68*tree.r)+vec3(.026,.042,.06);
  }else if(tex.x < -4.5)col*=vec3(.24,.26,.18);
  else if(tex.x < -1.5 && tex.x > -3.5)col*=.91;
  pixel=vec4(mix(col*.84,mist,fog),1.);
}
)glsl";
constexpr auto surface = R"glsl(
in vec3 point;
in mediump vec3 tint, mist;
in vec2 tex;
in mediump float fog;
uniform sampler2D foliage, grain, stone, meadow;
uniform vec2 rotation;
out vec4 pixel;
void main(){
  if(point.y<0.) discard;
  mediump vec3 col=tint;
  if(tex.x>=0.){
    vec2 needle=foliageUV(tex);
    mediump vec4 tree=texture(foliage,needle);
    mediump float coverage=smoothstep(.055,.82,tree.a);
    if(coverage<.01) discard;
    tree.rg/=max(tree.a,.3);
    mediump float crown=tex.y;
    mediump float backlit=smoothstep(.36,1.,crown)*tree.r;
    mediump float exposure=tree.r*tree.r;
    col=mix(tint,vec3(.21,.14,.095),tree.g)*(.14+exposure*.82);
    col=col*vec3(.84,.87,.92)+vec3(.029,.051,.075)+vec3(.17,.093,.032)*backlit;
    mediump float sunward=clamp(.12+(fract(needle.x*4.)-.5)*2.6*dot(rotation,vec2(sun,-1.)),0.,1.);
    mediump vec3 tips=vec3(.64,.68,.39)*sunward*exposure*smoothstep(.24,.83,crown);
    col=mix(col,vec3(.019,.021,.014)+col*vec3(.87,1.04,.82)+tips,daylight);
    pixel=vec4(mix(col,mist,fog),coverage);
    return;
  }else if(tex.x < -4.5){
    vec3 grass=texture(meadow,point.xz*.24).rgb;
    vec3 soil=texture(stone,point.xz*.43+point.y*.28).rgb;
    float patches=smoothstep(.18,.72,texture(grain,point.xz*.003).r);
    float bank=1.-smoothstep(.11,1.68,point.y+.6*patches);
    vec3 moss=mix(grass,vec3(grass.g)*vec3(.52,.63,.48),.42+.47*daylight);
    vec3 ground=mix(moss,soil*(.52+.76*bank),max(bank,patches*.65));
    col*=ground*(.49+.98*soil.r+.32*patches)*vec3(.94,1.,.91);
  }else if(tex.x < -3.5){
    float band=abs(fract(tex.y*8.+.5)-.5);
    float seam=1.-smoothstep(.006,.012+fwidth(tex.y)*6.,band);
    float weave=texture(grain,point.xy*.24).r;
    col=col*(.94+.09*weave-.135*seam)+vec3(.045,.05,.068);
  }else if(tex.x < -2.5){
    // Blend two projections so steep faces and shallow slopes retain rock detail.
    vec2 radial=normalize(point.xz);
    vec2 uv=vec2(98.*(radial.x+.32*radial.y),point.y);
    float n=texture(grain,uv*.0014).r*.54+texture(grain,uv*.006).g*.46;
    float rock=texture(stone,point.xz*.264+point.y*vec2(.15,-.147)).r;
    float strata=texture(stone,uv*.19).r;
    float gravel=clamp(.98+2.16*(rock-.405)+1.97*(strata-.405)+.61*(n-.5),.26,1.71);
    float drift=n+.73*(strata-.4)+.32*(rock-.4);
    float snow=smoothstep(.23,.289,tex.y+.23*(drift-.51));
    float scree=smoothstep(.078,.127,tex.y+.12*(n-.53)+.077*(strata-.4));
    col*=gravel*mix(vec3(.28,.44,.32),vec3(1.),scree);
    float chute=smoothstep(.66,.81,drift)*smoothstep(.068,.117,tex.y);
    float apron=smoothstep(.68,.81,n+.32*(rock-.4))*smoothstep(.016,.04,tex.y);
    col=mix(col,vec3(.68,.697,.715)+col*.31,max(snow,max(apron,chute)*daylight));
    pixel=vec4(mix(col,mist,fog),1.);
    return;
  }else if(tex.x < -1.5){
    vec3 a=texture(stone,point.xy*.48+point.z*vec2(.11,.27)).rgb;
    vec3 b=texture(stone,point.zy*.71+point.x*vec2(.21,-.23)).rgb;
    col*=pow(max(a+b,vec3(.01)),vec3(1.6))*1.39;
    col=mix(col,vec3(dot(col,vec3(.27,.58,.15))),.55);
    col*=.53+.47*smoothstep(.0,.23,point.y);
    col*=.47+.53*smoothstep(.0,.26,point.y);
  }else{
    col=col*vec3(.88,.84,.81)+vec3(.03,.046,.066);
  }
  float light=sunlight(point);
  col*=mix(vec3(.53,.61,.69),vec3(1.04)+.055*daylight,light);
  col=col/(1.+max(col-.56,vec3(0.))*.86);
  pixel=vec4(mix(col,mist,fog),1.);
}
)glsl";
constexpr auto model = R"glsl(
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
layout(location=3) in vec4 placement;
layout(location=4) in vec3 color;
layout(location=5) in vec4 turn;
layout(location=6) in vec4 joints;
layout(location=7) in vec4 weights;
uniform bool skinned;
uniform highp sampler2D palette;
mat4 bone(float j){
  int row=int(j+.5);
  return mat4(texelFetch(palette,ivec2(0,row),0),texelFetch(palette,ivec2(1,row),0),
              texelFetch(palette,ivec2(2,row),0),texelFetch(palette,ivec2(3,row),0));
}
uniform float mirror,aspect;
uniform vec2 rotation;
out vec3 point,N,tint;
out vec2 tex;
void main(){
  vec3 rest=position,axis=normal;
  if(skinned){
    mat4 m=bone(joints.x)*weights.x+bone(joints.y)*weights.y+bone(joints.z)*weights.z+bone(joints.w)*weights.w;
    rest=(m*vec4(position,1.)).xyz;
    // Normals use the cofactor (inverse transpose up to scale) of the blended matrix,
    // so non-uniform scale shades exactly like a static import.
    mat3 a=mat3(m);
    mat3 c=mat3(cross(a[1],a[2]),cross(a[2],a[0]),cross(a[0],a[1]));
    axis=c*normal*(dot(a[0],c[0])<0.?-1.:1.);
  }
  point=rest*placement.w;
  point+=2.*cross(turn.xyz,cross(turn.xyz,point)+turn.w*point);
  point+=placement.xyz;
  N=axis+2.*cross(turn.xyz,cross(turn.xyz,axis)+turn.w*axis);
  tint=color;
  tex=uv;
  if(mirror==0.){
    gl_Position=vec4(lightSpace(point)*2.-1.,1.);
  }else{
    vec3 p=vec3(point.x,point.y*mirror,point.z)-eye;
    float d=dot(p,camForward);
    gl_Position=vec4(dot(p,camRight)*focal/aspect,dot(p,camUp)*focal+.16*d,1.0004*d-.12,d);
  }
}
)glsl";
constexpr auto modelDepth = R"glsl(
in vec2 tex;
uniform vec4 base,material;
uniform bvec3 maps;
uniform sampler2D albedo;
void main(){
  if(material.w>=0. && base.a*(maps.x?texture(albedo,tex).a:1.)<material.w)discard;
}
)glsl";
constexpr auto modelSurface = R"glsl(
in vec3 point,N,tint;
in vec2 tex;
uniform vec4 base,material;
uniform float mirror;
uniform bool coverage;
uniform bvec3 maps;
uniform sampler2D albedo,normalMap,metalRough;
out vec4 pixel;
vec3 mapped(vec3 n){
  vec3 a=dFdx(point),b=dFdy(point);
  vec2 u=dFdx(tex),v=dFdy(tex);
  vec3 x=cross(b,n),y=cross(n,a);
  vec3 t=x*u.x+y*v.x,bt=x*u.y+y*v.y;
  float inv=inversesqrt(max(1.e-24,max(dot(t,t),dot(bt,bt))));
  vec3 detail=texture(normalMap,tex).xyz*2.-1.;
  return normalize(n*detail.z+(t*detail.x+bt*detail.y)*inv*material.z);
}
void main(){
  vec4 sampleColor=maps.x?texture(albedo,tex):vec4(1.);
  vec3 n=normalize(N);
  if(maps.y && mirror>0.)n=mapped(n);
  vec2 rm=material.xy*(maps.z?texture(metalRough,tex).gb:vec2(1.));
  float alpha=sampleColor.a*base.a;
  float mask=1.;
  if(material.w>=0. && coverage && mirror>0.){
    mask=clamp(.5+(alpha-material.w)/max(fwidth(alpha),.01),0.,1.);
  }else if(alpha<material.w)discard;
  if((mirror<0. && point.y<0.) || mask==0.)discard;
  vec3 color=pow(sampleColor.rgb,vec3(2.2))*base.rgb*tint;
  vec3 v=normalize(eye*vec3(1.,mirror,1.)-point);
  vec3 l=normalize(vec3(sun,mix(.37,1.06,daylight),-1.));
  vec3 h=normalize(l+v);
  float nl=max(dot(n,l),0.), nv=max(.001,dot(n,v));
  float rough=clamp(rm.x,.09,1.),a2=rough*rough*rough*rough;
  float nh=max(dot(n,h),0.),q=nh*nh*(a2-1.)+1.;
  float k=(rough+1.)*(rough+1.)*.125;
  float spec=.25*a2/(q*q*mix(nv,1.,k)*mix(nl,1.,k));
  vec3 f0=mix(vec3(.04),color,rm.y);
  vec3 f=f0+(1.-f0)*pow(1.-clamp(dot(v,h),0.,1.),5.);
  vec3 diffuse=color*(1.-rm.y);
  vec3 direct=mix(vec3(1.57,.91,.45),vec3(1.4,1.33,1.21),daylight)*nl*sunlight(point);
  vec3 ambient=mix(vec3(.11,.095,.075),vec3(.4,.51,.69),n.y*.5+.5);
  vec3 env=mix(vec3(.12,.14,.11),vec3(.73,.84,1.),smoothstep(-.32,.4,reflect(-v,n).y));
  vec3 lit=ambient*diffuse+env*f0*(1.-.52*rough)+direct*(diffuse*(1.-f)+spec*f);
  vec3 col=pow(max(lit,vec3(0.)),vec3(1./2.2));
  col/=1.+max(col-.67,vec3(0.))*.78;
  float fog=murky(1.-exp(-max(length(eye.xz-point.xz)-13.,0.)*.0073),length(eye.xz-point.xz));
  vec3 mist=murkMist(mix(vec3(.67,.72,.81),vec3(.856,.897,.927),daylight));
  pixel=vec4(mix(col*(mirror<0.?.84:1.),mist,fog),mask);
}
)glsl";
constexpr auto fullscreen = R"glsl(
out vec2 uv;
void main(){
  uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
  gl_Position=vec4(uv*2.-1.,1.,1.);
}
)glsl";
constexpr auto sky = R"glsl(
in vec2 uv;
uniform sampler2D reflection, grain, panorama;
uniform highp sampler2D skyMap;
uniform bool hdri;
uniform vec2 skyParams; // rotation in turns, exposure multiplier
uniform float aspect, time;
uniform vec2 rotation;
out vec4 pixel;
vec3 atmosphere(vec3 r){
  if(hdri){ // Equirectangular HDRI; below the horizon it is mirrored, as water reflects it
    vec3 d=normalize(vec3(r.x,abs(r.y),r.z));
    vec2 coords=vec2(.5+atan(d.x,-d.z)*.159155-skyParams.x,acos(clamp(d.y,-1.,1.))*.31831);
    vec3 c=textureLod(skyMap,coords,0.).rgb*skyParams.y;
    return pow(1.-exp(-c),vec3(1./2.2));
  }
  float longitude=atan(dot(r.xz,rotation),dot(r.xz,vec2(rotation.y,-rotation.x)))+atan(rotation.y,rotation.x)-atan(sun);
  float elevation=atan(abs(r.y)*inversesqrt(max(dot(r.xz,r.xz),1e-8)));
  vec2 coords=vec2(.609+longitude*.159155,1.-max(.0,elevation-.064)*1.528);
  vec3 sky=textureLod(panorama,coords,0.).rgb;
  float dist=length(vec2(sin(.5*longitude)*2.,elevation-.121));
  sky=clamp((sky-.45)*1.16+.45,0.,1.);
  sky+=vec3(.42,.26,.09)*exp(-dist*9.);
  vec3 cloud=vec3(.77,.831,.88)+.23*(sky.b-.42);
  return mix(mix(sky,vec3(1.,1.,.94),1.-smoothstep(.008,.009,dist)),cloud,daylight);
}
void main(){
  vec2 p=(uv*2.-vec2(1.,1.16))*vec2(aspect,1.)/focal;
  vec3 r=camRight*p.x+camUp*p.y+camForward;
  vec3 col;
  if(r.y<0.){
    float depth=-r.y;
    vec2 dir=r.xz;
    vec2 world=eye.xz+eye.y*dir/max(.009,depth);
    vec2 flow=vec2(time*.00072,time*.0014);
    vec2 q=world*vec2(.0046,.014);
    vec2 a=texture(grain,q*.48+flow).rg-.5;
    vec2 b=texture(grain,q-flow*1.25).ba-.5;
    vec2 c=texture(grain,q*3.7+flow*2.1).rg-.5;
    vec2 normal=(a*.66+b*.52+c*.35)*waves;
    vec2 delta=normal*vec2(.028,.059)*smoothstep(.0,.075,depth)*(1.-.68*daylight);
    vec4 reflected=texture(reflection,uv+delta);
    vec3 sky=atmosphere(r+(camRight*(delta.x*aspect)+camUp*delta.y)*(2./focal));
    vec3 lake=sky*(1.-reflected.a)+reflected.rgb;
    float incidence=clamp(depth/length(dir)+normal.y*.14,0.,1.);
    float fresnel=.22+.78*pow(1.-incidence,3.25);
    float light=sunlight(vec3(world.x,0.,world.y));
    vec3 water=mix(vec3(.04,.102,.137),vec3(.095,.283,.319),daylight);
    water=water*(.52+.48*light)+.036*normal.x;
    col=mix(water,lake*vec3(.89,.92,.99),fresnel*(1.-.51*daylight));
    float ray=dot(normalize(dir),normalize(vec2(sun,-1.)));
    float sparkle=exp((ray-1.)*264.)*smoothstep(.24,.63,normal.y+.1*normal.x);
    col+=vec3(1.,.82,.47)*sparkle*(1.-reflected.a)*(1.-daylight)*light;
    float far=eye.y*length(dir)/max(.009,depth);
    col=mix(col,murkMist(mix(vec3(.63,.71,.81),vec3(.856,.897,.927),daylight)),murky(0.,far));
  }else{
    col=atmosphere(r);
    float up=clamp(r.y*inversesqrt(max(dot(r.xz,r.xz),1e-8)),0.,1.);
    col=mix(col,murkMist(mix(vec3(.63,.71,.81),vec3(.856,.897,.927),daylight)),murk*(.97-.55*up));
  }
  col*=1.-.21*dot(uv-.5,uv-.5);
  pixel=vec4(col,1.);
}
)glsl";
constexpr auto particle = R"glsl(
layout(location=0) in vec4 body;  // position, size
layout(location=1) in vec4 paint; // colour, opacity
layout(location=2) in vec2 extra; // stretch, glow
uniform float aspect,mirror;
out vec2 corner;
out vec4 col;
out float glowing,haze;
void main(){
  vec2 c=vec2(gl_VertexID&1,gl_VertexID>>1)*2.-1.;
  corner=c;
  vec3 up=extra.x>1.01?vec3(0.,1.,0.):camUp;
  vec3 point=body.xyz+camRight*c.x*body.w+up*c.y*body.w*extra.x;
  vec3 p=vec3(point.x,point.y*mirror,point.z)-eye;
  float d=dot(p,camForward);
  gl_Position=vec4(dot(p,camRight)*focal/aspect,dot(p,camUp)*focal+.16*d,1.0004*d-.12,d);
  haze=murky(1.-exp(-max(length(p.xz)-13.,0.)*.004),length(p.xz));
  col=paint;
  glowing=extra.y;
}
)glsl";
constexpr auto particleSurface = R"glsl(
in vec2 corner;
in vec4 col;
in float glowing,haze;
out vec4 pixel;
void main(){
  float r=dot(corner,corner);
  if(r>1.)discard;
  float a=col.a*(1.-r)*(1.-r);
  vec3 lit=mix(col.rgb*(.42+.58*max(daylight,.35)),col.rgb*(1.+.5*(1.-r)),glowing);
  vec3 mist=murkMist(mix(vec3(.63,.71,.81),vec3(.856,.897,.927),daylight));
  lit=mix(lit,mist,haze*(1.-.6*glowing));
  a*=1.-.5*haze*glowing;
  pixel=vec4(lit*a,a*(1.-glowing)); // Premultiplied; glowing particles add light
}
)glsl";

// Post-processing: bloom (bright pass, separable blur) and the colour grade.
constexpr auto bloomPrep = R"glsl(
in vec2 uv;
uniform sampler2D gSource;
uniform vec2 gTexel;
uniform float gThreshold;
out vec4 pixel;
vec3 lin(vec2 p){return pow(texture(gSource,p).rgb,vec3(2.2));}
void main(){
  vec3 c=(lin(uv+gTexel*vec2(-.5,-.5))+lin(uv+gTexel*vec2(.5,-.5))+lin(uv+gTexel*vec2(-.5,.5))+lin(uv+gTexel*vec2(.5,.5)))*.25;
  float l=max(c.r,max(c.g,c.b)),knee=.5*gThreshold+1e-4;
  float soft=clamp(l-gThreshold+knee,0.,2.*knee);
  soft=soft*soft/(4.*knee);
  pixel=vec4(c*max(soft,l-gThreshold)/max(l,1e-4),1.);
}
)glsl";
constexpr auto blur = R"glsl(
in vec2 uv;
uniform sampler2D gSource;
uniform vec2 gStep;
out vec4 pixel;
void main(){
  vec3 c=texture(gSource,uv).rgb*.2270270;
  c+=(texture(gSource,uv+gStep*1.3846154).rgb+texture(gSource,uv-gStep*1.3846154).rgb)*.3162162;
  c+=(texture(gSource,uv+gStep*3.2307692).rgb+texture(gSource,uv-gStep*3.2307692).rgb)*.0702703;
  pixel=vec4(c,1.);
}
)glsl";
constexpr auto grade = R"glsl(
in vec2 uv;
uniform sampler2D gFrame, gBloom;
uniform highp sampler3D gLut;
uniform vec2 gTexel;
uniform float gAspect, gSeed, gExposure, gBrightness, gContrast, gSaturation, gVibrance, gGamma,
  gTemperature, gTint, gShadows, gHighlights, gFade, gVignette, gGrain, gSharpen, gChromatic, gBloomAmount,
  gLutStrength, gRolloff;
uniform vec3 gShadowTint, gHighlightTint, gLutLow, gLutRange;
uniform vec2 gLutMap; // scale, offset for texel centres
uniform bool gUseLut;
out vec4 pixel;
const vec3 luma=vec3(.2126,.7152,.0722);
void main(){
  vec2 d=uv-.5;
  vec3 c=texture(gFrame,uv).rgb;
  if(gChromatic>0.){
    vec2 o=d*gChromatic*.012;
    c=vec3(texture(gFrame,uv+o).r,c.g,texture(gFrame,uv-o).b);
  }
  if(gSharpen>0.){
    vec3 n=texture(gFrame,uv+vec2(gTexel.x,0.)).rgb+texture(gFrame,uv-vec2(gTexel.x,0.)).rgb+
           texture(gFrame,uv+vec2(0.,gTexel.y)).rgb+texture(gFrame,uv-vec2(0.,gTexel.y)).rgb;
    c=clamp(c+gSharpen*(c-n*.25),0.,1.);
  }
  c=pow(c,vec3(2.2)); // Linear light
  if(gBloomAmount>0.)c+=texture(gBloom,uv).rgb*gBloomAmount;
  c*=exp2(gExposure);
  vec3 wb=vec3(1.+.2*gTemperature,1.-.2*gTint,1.-.2*gTemperature);
  c*=wb/dot(wb,luma);
  float l=dot(c,luma);
  c*=1.+gShadows*.8*(1.-smoothstep(0.,.35,l))+gHighlights*.6*smoothstep(.35,1.,l);
  c*=mix(gShadowTint,gHighlightTint,smoothstep(.05,.6,l));
  c=.18*pow(max(c,0.)/.18,vec3(gContrast));
  // Soft highlight roll-off, only when exposure, bloom, contrast or highlights push past white
  c=mix(c,mix(c,.8+.2*(1.-exp(-(c-.8)/.2)),step(.8,c)),gRolloff);
  c=pow(max(c,0.),vec3(1./2.2)); // Display
  c+=gBrightness*.35;
  c=pow(max(c,0.),vec3(1./gGamma));
  float y=dot(c,luma);
  c=mix(vec3(y),c,gSaturation);
  float chroma=max(c.r,max(c.g,c.b))-min(c.r,min(c.g,c.b));
  c=mix(vec3(y),c,1.+gVibrance*(1.-clamp(chroma,0.,1.)));
  c+=gFade*(.15-.15*c);
  c=clamp(c,0.,1.);
  if(gUseLut)
    c=mix(c,texture(gLut,clamp((c-gLutLow)/gLutRange,0.,1.)*gLutMap.x+gLutMap.y).rgb,gLutStrength);
  float v=length(d*vec2(gAspect,1.))/length(vec2(gAspect,1.)*.5);
  c*=1.-gVignette*.85*smoothstep(.35,1.,v);
  if(gGrain>0.){
    float n=fract(sin(dot(gl_FragCoord.xy+gSeed*vec2(37.1,17.3),vec2(12.9898,78.233)))*43758.5453)-.5;
    c+=n*gGrain*.2*(1.-.5*dot(c,luma));
  }
  pixel=vec4(clamp(c,0.,1.),1.);
}
)glsl";

// HUD: rounded rectangles (SDF), SDF text and images, in pixel coordinates.
constexpr auto hudVertex = R"glsl(
layout(location=0) in vec2 aPos;
layout(location=1) in vec2 aUv;
layout(location=2) in vec4 aColor;
layout(location=3) in vec4 aBorder;
layout(location=4) in vec4 aParams; // mode, radius | outline, border width, softness
layout(location=5) in vec2 aSize;
uniform vec2 hudScreen;
out vec2 vUv;
out vec4 vColor, vBorder, vParams;
out vec2 vSize;
void main(){
  vUv=aUv; vColor=aColor; vBorder=aBorder; vParams=aParams; vSize=aSize;
  gl_Position=vec4(aPos.x/hudScreen.x*2.-1.,1.-aPos.y/hudScreen.y*2.,0.,1.);
}
)glsl";
constexpr auto hudFragment = R"glsl(
in vec2 vUv;
in vec4 vColor, vBorder, vParams;
in vec2 vSize;
uniform sampler2D hudAtlas, hudImage;
out vec4 pixel;
void main(){
  int mode=int(vParams.x+.5);
  if(mode==1){ // SDF text with optional outline
    float d=texture(hudAtlas,vUv).r;
    float w=max(fwidth(d)*.7,1e-3);
    float t=.5-vParams.z; // Weight: a lower threshold makes strokes bolder
    float fill=smoothstep(t-w,t+w,d);
    float o=vParams.y;
    if(o>0.){
      float edge=smoothstep(t-o-w,t-o+w,d);
      vec4 c=mix(vBorder,vColor,fill);
      pixel=vec4(c.rgb,c.a*edge);
    }else
      pixel=vec4(vColor.rgb,vColor.a*fill);
  }else if(mode==2){
    pixel=texture(hudImage,vUv)*vColor;
  }else{ // Rounded rectangle: fill, border, soft edge
    vec2 p=(vUv-.5)*vSize;
    float r=min(vParams.y,min(vSize.x,vSize.y)*.5);
    vec2 q=abs(p)-vSize*.5+r;
    float d=length(max(q,0.))+min(max(q.x,q.y),0.)-r;
    float soft=max(vParams.w,1.);
    float a=1.-smoothstep(-soft*.5,soft*.5,d);
    vec4 c=vColor;
    if(vParams.z>0.)
      c=mix(vColor,vBorder,smoothstep(-vParams.z-.5,-vParams.z+.5,d));
    pixel=vec4(c.rgb,c.a*a);
  }
}
)glsl";
} // namespace rylvo::shaders
