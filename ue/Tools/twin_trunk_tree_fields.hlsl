struct TwinTreeNoise {
 float hash(float3 p) { return frac(sin(dot(p,float3(127.1,311.7,74.7)))*43758.5453); }
 float noise(float3 p) {
  float3 i=floor(p),f=frac(p);f=f*f*(3-2*f);
  float a=lerp(lerp(hash(i),hash(i+float3(1,0,0)),f.x),
               lerp(hash(i+float3(0,1,0)),hash(i+float3(1,1,0)),f.x),f.y);
  float b=lerp(lerp(hash(i+float3(0,0,1)),hash(i+float3(1,0,1)),f.x),
               lerp(hash(i+float3(0,1,1)),hash(i+1),f.x),f.y);
  return lerp(a,b,f.z);
 }
};
TwinTreeNoise n;
float footprint=max(length(ddx(LocalPosition)),length(ddy(LocalPosition)));
if(UV.x<1.5) {
 float2 L=float2(UV.x,1-UV.y);
 float rib=1-smoothstep(.009,.028,abs(L.x-.5));
 float side=1-smoothstep(.018,.050,abs(frac(L.y*6.0-abs(L.x-.5)*2.1)-.5));
 float grain=n.noise(float3(L*float2(27,35),4));
 float mottling=n.noise(float3(L*float2(7,13),1));
 float edge=smoothstep(.30,.48,abs(L.x-.5));
 return Color.rgb*(.83+.21*mottling+.10*grain)*(1-.12*side)*lerp(1,1.10,edge)
       +rib*float3(.004,.006,.001);
}
float3 P;
float height=LocalPosition.z*.01;
if(MotionMask<.5) {
 P=LocalPosition*.01;
 // A continuous field crosses the organic fork without limb UV chart seams.
 P.x-=tanh(P.x*.40)*2.3*smoothstep(8,18,P.z);
} else {
 float a=(UV.x-2)*6.283185307;
 P=float3(cos(a),sin(a),UV.y);
}
// Corky, broken plates replace the long pale streaks. All large wood uses
// one local field so the swollen old forks have no independent UV seams.
float warp=(n.noise(P*float3(1.2,1.2,.65))-.5)*1.1;
float3 Q=P*float3(5.6,5.6,1.35);Q.xy+=warp;
float plate=n.noise(Q);
float breaks=n.noise(P*float3(2.1,2.1,2.8));
float fissure=(1-smoothstep(.19,.34,plate))*(.55+.45*breaks);
// Keep the old tonal envelope at distance. Resolve fibres only on rooted
// wood, where the local field is continuous across the two stem charts.
float detail=(1-smoothstep(1.5,5.0,footprint))*(1-step(.5,MotionMask));
float chips=.5, split=0, lip=0, grain=0, fleck=0;
float3 mossP=P;
[branch] if(detail>0) {
 // Bend longitudinal cracks around the old cork plates. Rotate each finer
 // octave away from the previous lattice so the moss has no square grid.
 float3 R=float3(.80*P.x+.60*P.y,.80*P.y-.60*P.x,P.z);
 float curl=n.noise(R*float3(11,11,6)+3)-.5;
 float3 B=R+float3(plate-.5,breaks-.5,warp)*.084+float3(curl,-curl,curl)*.035;
 float fold=n.noise(B*float3(10,10,1.9));
 float3 F=float3(.64*B.x-.77*B.y,.77*B.x+.64*B.y,B.z);
 float fibre=n.noise(F*float3(41,41,6)+curl);
 float edge=abs(fold-.49+.17*(fibre-.5));
 float width=lerp(.024,.094,breaks);
 // Let raised fibres interrupt a furrow before it closes into a contour.
 float torn=smoothstep(.28,.67,fibre+.34*curl)*detail;
 split=(1-smoothstep(.004,width,edge))*torn;
 lip=(1-smoothstep(.004,.050,abs(edge-width)))*torn;
 grain=(fibre-.5)*detail;
 mossP+=float3(curl,fold-.5,fibre-.5)*(.085*detail);
 float fine=1-smoothstep(.42,1.7,footprint);
 float3 tuft=float3(.8*R.x+.6*R.z,R.y,.8*R.z-.6*R.x)+float3(curl,warp,fold)*.026;
 float velvet=n.noise(tuft*57);
 fleck=(n.noise(float3(F.x,F.z,F.y)*131+velvet)-.5)*fine;
 chips=saturate(.5+detail*((velvet-.5)*.95+fleck*.75));
}
float age=n.noise(P*float3(.78,.78,.55));
float3 bark=lerp(float3(.032,.022,.014),float3(.150,.105,.066),age);
bark*=.65+.39*chips+.20*plate;
bark=lerp(bark,float3(.015,.012,.008),fissure*.86);
float flake=smoothstep(.59,.82,plate)*smoothstep(.38,.70,breaks);
bark=lerp(bark,float3(.185,.161,.119)*(.7+.3*chips),flake*.48);
float anchored=1-step(.5,MotionMask);
float damp=(1-smoothstep(.3,5.5,height))*anchored;
bark*=1-.40*damp;
// Patchy moss climbs the wet lower bole and the recessed bark, with sparse
// old lichen higher up. This is pigment and relief, never emitted light.
float mossField=n.noise(mossP*float3(1.35,1.35,1.1)+float3(13,2,7));
mossField+=.25*n.noise(mossP*float3(5.2,5.2,4.3))+.10*(chips-.5);
float moss=smoothstep(.43,.73,mossField)*(damp*.92+.12*anchored);
moss*=.62+.38*smoothstep(.15,.6,plate);
float3 mossColor=lerp(float3(.015,.028,.006),float3(.067,.102,.022),chips);
bark=lerp(bark,mossColor,moss);
float lichen=smoothstep(.76,.91,n.noise(mossP*float3(2.8,2.8,1.9))+.15*fleck)
             *(1-fissure)*(1-moss)*anchored;
bark=lerp(bark,float3(.160,.170,.113),lichen*.48);
return bark*(1+(.68*grain+.23*lip-.60*split)*(1-.50*moss)+.30*fleck);
