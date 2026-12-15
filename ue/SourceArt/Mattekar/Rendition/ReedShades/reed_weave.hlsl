// UV in cm across the roll and down the hanging reed. Negative U is hardware.
float2 Footprint = max(fwidth(UV), .001);
if (UV.x < 0) return Tint;
float Reed = UV.y / 4.6 + .045*sin(UV.x*.09);
float Strand = frac(Reed);
float Groove = smoothstep(.0,.13,Strand) * (1 - smoothstep(.78,1,Strand));
float Cane = frac(sin(floor(Reed) * 113.51) * 431.31);
float Light = lerp(.86, 1.10, Cane) * (.49 + .55*Groove + .14*sin(Strand*6.283));
float Grain = sin(UV.y * 4.1 + .45 * sin(UV.x * .17));
Light += .05 * Grain * (1-smoothstep(.24,.76,Footprint.y));
Light = lerp(Light, .92, smoothstep(1.9, 5.8, Footprint.y));

// Lashings in pairs. Filter to a single thicker line at street distances.
float Width = max(.65, Footprint.x * .46);
float Distance = abs(frac((UV.x + .28*sin(Reed*3.14))/34 + .34) - .5)*34;
float Thread = abs(Distance - 1.08);
float Pair = saturate((.59+Width-Thread)/(2*Width));
float Cord = saturate((1.36+Width-Distance)/(2*Width));
float Tie = lerp(Pair, Cord, smoothstep(.6,2,Width)) * (1 - smoothstep(6,16,Width));
return Tint * Light * lerp(float3(1,1,1), float3(.19,.15,.14), Tie);
