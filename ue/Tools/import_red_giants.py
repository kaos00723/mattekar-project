"""Rebuild the two tiered red giants and the thin surviving top from SourceArt."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tree_spray_material import build


build('/Game/Mattekar/Rendition/WorldArt/RedGiants', ('red-spire', 'red-fir', 'red-snag'),
      'M_RedGiants', 'RedGiant', 'Fir tips and furrowed red bark', r"""
BarkHeight=0;
[branch] if (UV.x < 1.5)
{
 float3 Fir = Spray*Color.rgb*float3(1.43,1.22,1.66);
 return Fir*lerp(float3(1,1,1), float3(.20,.91,.12), saturate(Winter)*saturate(Cover));
}
// Match pigment, crevices and worn edges to the mip-filtered bark slopes.
// The low-frequency variation on the shaft comes from the fluted geometry.
float cord=saturate(BarkMap.b);
// Retain the red of the inner fibres down in the clefts. Limit
// the amber highlights on worn ridges under direct sunlight.
float ridge=smoothstep(.14,.83,cord);
float3 tone=lerp(float3(.56,.47,.37),float3(2.13,2.09,1.95),ridge);
float3 wood=Color.rgb*tone;
float moss=smoothstep(.42,.86,cord)*(1-smoothstep(83,687,Local.z))*saturate((Color.g/Color.r-.24)*4);
return lerp(wood,float3(.086,.132,.024)*(.42+cord),moss);
""")
