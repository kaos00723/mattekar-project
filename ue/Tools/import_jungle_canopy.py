"""Rebuild the tropical umbrella from public SourceArt outside PIE."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tree_spray_material import build


build('/Game/Mattekar/Rendition/WorldArt/JungleCanopy', ('jungle-canopy',),
      'M_JungleCanopy', 'Umbrella', 'Lime sprays and fluted lichen bark', r"""
BarkHeight=0;
[branch] if (UV.x < 1.5)
{
 // The evergreen hardens from lime to deep green beneath the settled snow.
 float3 Summer=Spray * Color.rgb * float3(2.20,2.43,1.78);
 return Summer * lerp(float3(1,1,1),float3(.135,.31,.18),saturate(Winter)*saturate(Cover));
}
struct Bark {
 float hash(float2 p) { return frac(sin(dot(p,float2(127.1,311.7)))*43758.5453); }
 float noise(float2 p) {
  float2 i=floor(p), f=frac(p); f=f*f*(3-2*f);
  return lerp(lerp(hash(i),hash(i+float2(1,0)),f.x),
              lerp(hash(i+float2(0,1)),hash(i+1),f.x),f.y);
 }
};
Bark n;
// Instance centimetres give both sides of the socket the same grain.
// Turn it down the bough only beyond the collar. All texture coordinates
// are at rest, so the wind cannot move the grain through the wood.
float r=length(Local.xy);
float z=Local.z;
float limb=smoothstep(78,198,r)*smoothstep(1100,1240,z);
float2 axial=float2(dot(Local.xy,float2(.73,.68)),z);
float2 crossgrain=float2(dot(Local.xy,float2(-.68,.73)),z);
float2 bough=float2((UV.x-2)*123,-UV.y*100);
float2 p=lerp(axial,bough,limb);
float2 q=lerp(crossgrain,bough+31,limb);
float burl=n.noise(p*float2(.021,.014))+.52*n.noise(q*.033);
float warp=n.noise(q*float2(.04,.025))-.5;
p.x+=7*warp+1.9*(n.noise(p*float2(.12,.044))-.5);
q.x+=5*burl;
float wide=n.noise(p*float2(.145,.022));
float ribbon=n.noise(q*float2(.32,.053));
float thread=n.noise(float2(.83*p.x+1.6*ribbon,.098*p.y));
float grain=n.noise(float2(1.23*q.x+1.1*wide,.26*q.y));
float pores=n.noise(p*float2(1.6,2.9));
float lenticel=smoothstep(.81,.99,n.noise(float2(q.x*.38,q.y*.74+wide*4))+.062*pores);
float strip=n.noise(float2(.081*q.x+.44*wide,.018*q.y+.29*warp));
float scar=smoothstep(.49,.93,strip+.21*(grain-.5))*(1-smoothstep(.26,.66,ribbon));
float rift=1-smoothstep(.052,.18,abs(.47-thread+.15*(grain-.5)));
float film=smoothstep(.51,1.24,burl+.24*(pores-.5)+.24*(ribbon-.5));
float moss=film*(1-smoothstep(58,530,z))*(.66+.46*wide);
float3 pale=lerp(float3(.72,.69,.305),float3(.99,.97,.55),.25+.46*wide+.29*burl);
float tone=1.11+.19*(ribbon-.5)+.16*(strip-.5)+.12*(grain-.5)+.095*(pores-.5)-.073*rift-.14*lenticel-.17*scar;
BarkHeight=.75*wide+.46*ribbon+.12*grain+.056*pores-.12*rift-.12*lenticel-.28*scar;
return lerp(pale,float3(.29,.37,.09),moss*.41)*tone;
""", ambient=.4)
