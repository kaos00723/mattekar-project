// RGB is the dry pigment. Alpha is relief in rest-space cm, also used for
// roughness and transmission. All wood uses the same continuous rest field.
struct ForkNoise {
 float hash(float3 p) {
  p=frac(p*float3(.1031,.1030,.0973));
  p+=dot(p,p.yxz+33.33);
  return frac((p.x+p.y)*p.z);
 }
 float noise(float3 p) {
  float3 i=floor(p),f=frac(p);
  f=f*f*(3-2*f);
  float a=lerp(lerp(hash(i),hash(i+float3(1,0,0)),f.x),
               lerp(hash(i+float3(0,1,0)),hash(i+float3(1,1,0)),f.x),f.y);
  float b=lerp(lerp(hash(i+float3(0,0,1)),hash(i+float3(1,0,1)),f.x),
               lerp(hash(i+float3(0,1,1)),hash(i+1),f.x),f.y);
  return lerp(a,b,f.z);
 }
};
ForkNoise n;
if(UV.x<1.5) {
 // Preserve the original green finish and let the tips of the marsh sprays
 // pick up more yellow light than the deep leaves around the boughs.
 float sun=smoothstep(.068,.197,Color.g);
 float3 marsh=Color.g*lerp(float3(.73,1.03,.076),float3(2.98,4.03,.188),sun);
 marsh*=1.03+.18*sin(51*Color.r+12*Color.g);
 float3 base=lerp(Color.rgb,marsh,Olive);
 // Cluster cards start greener, stand more upright and receive more
 // direct light than the individual blades. Match their aggregate value.
 if(Blade.w<.5) {
  float3 tuft=base*lerp(.91,.61-.176*sun,Olive);
  return float4(tuft,0);
 }
 float x=abs(Blade.x);
 float y=Blade.y;
 float lateral=saturate(x/max(.01,Blade.z));
 float grain=n.noise(float3(UV*float2(46,68),Color.g*108));
 float wave=7.5*y-1.24*x-1.92*x*x+.11*sin(12*y)+.16*sign(Blade.x);
 float rib=(1-smoothstep(.004,.026-.015*y,x))*(1-.6*y);
 float veins=(1-smoothstep(.007,.064,abs(frac(wave)-.5)))*(1-lateral*lateral);
 float edge=smoothstep(.88,.99,lateral);
 float tissue=.82+.27*grain+.102*cos(6.283*wave);
 float3 gold=lerp(float3(.43,.65,.082),float3(.88,.93,.21),Olive);
 float3 leaf=lerp(base*tissue,gold*(.25+.51*sun),.66*rib+.26*veins+.24*edge);
 float rise=.10*rib+.038*veins+.022*cos(6.283*wave)+.017*grain;
 return float4(leaf,rise);
}

// Bend the grain progressively into the leader and shoulders. Rounding both
// ends of each turn avoids a crease across the forks or high on the arms.
float3 p=LocalPosition*.01;
// Continue the face of the trunk into the leader over the shallow
// ledge at 4.1 m. Use the same projection for the small flakes and
// the grain distortion, otherwise the cap cuts across the furrows.
float saddle=(1-smoothstep(.40,1.07,abs(p.x+.12)))*
             (1-smoothstep(.15,.86,abs(p.z-4.1)))*smoothstep(.03,.31,-p.y);
p.y=lerp(p.y,-.52+.32*(p.z-4.1),saddle);
float age=n.noise(p*float3(2.2,2.2,.85));
float curl=n.noise(p*float3(6,6,3.8));
float chip=n.noise(p*float3(27,27,16));
float scale=n.noise(p*float3(47,47,29));
float side=sign(p.x);
float lean=smoothstep(.61,1.57,abs(p.x)-.20*max(0.,p.z-6.)+.14*(age-.5))*smoothstep(2.32,3.85,p.z);
float4 h=p.z-float4(2.87,8.27,3.5,9.5)+.12*(age-.5);
float4 bend=.5*(h+sqrt(h*h+float4(.48,1.,.8,2.)));
float z=bend.x-bend.y;
float3 limb=p-float3(side*(1.14-.065*z)*z,-side*.109*z,0);
float3 core=p-float3(.218,.319,0)*(bend.z-bend.w);
// The leader rises behind the saddle. Foreshorten the depth coordinate
// there so a furrow wraps over the rim instead of ending in cross grain.
float throat=1-smoothstep(.28,1.34,abs(core.x));
core.y=lerp(core.y,.075*core.y+.195*core.y*rsqrt(.04+core.y*core.y),throat);
float2 warp=float2(.083,-.058)*(age-.5)+float2(.027,.023)*(curl-.5)
            +float2(.009,-.005)*(chip-.5);
limb.xy+=warp;
core.xy+=warp;
float3 pitch=float3(21,21,3.85);
float3 grainPitch=float3(65,65,9.3);
float plate=lerp(n.noise(core*pitch),n.noise(limb*pitch),lean);
float grain=lerp(n.noise(core*grainPitch),n.noise(limb*grainPitch),lean);
float3 finePitch=float3(151,151,30);
float fibre=lerp(n.noise(core*finePitch),n.noise(limb*finePitch),lean);
// Short furrows split into fine seams at the ends of uneven bark scales.
float gap=plate+.23*(grain-.5)+.095*(chip-.5);
float exposed=smoothstep(.25,.62,.52*curl+.48*chip);
float split=(1-smoothstep(.17,.40,gap))*exposed*(.57+.43*chip);
float lip=(1-smoothstep(.02,.13,abs(gap-.44)))*(.35+.65*exposed);
float crack=(1-smoothstep(.16,.40,grain+.17*(fibre-.5)))*smoothstep(.24,.58,scale);
float ridge=saturate(.26*lip+.23*plate+.28*grain+.34*fibre+.24*scale-.12);
float3 low=lerp(float3(.044,.038,.029),float3(.019,.010,.005),Olive);
float3 high=lerp(float3(.272,.242,.181),float3(.201,.131,.078),Olive);
float3 bark=lerp(low,high,smoothstep(.06,.95,ridge))*(.64+.40*age+.31*chip);
float flake=1-smoothstep(.012,.070,abs(grain+.18*fibre-.51));
bark*=1+.28*flake*exposed-.54*crack;
bark=lerp(bark,low*.38,split*.88);
float moss=smoothstep(.55,.78,curl*.32+age*.50+chip*.18)*(1-smoothstep(1.,6.4,p.z));
bark=lerp(bark,float3(.063,.083,.021)*(.32+fibre),moss*.78);
float height=.20*lip+.16*grain+.045*fibre-.49*split-.14*crack+.24*plate;
return float4(bark,height*lerp(1.,.17,MotionMask));
