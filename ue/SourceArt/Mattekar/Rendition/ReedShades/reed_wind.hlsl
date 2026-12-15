// Use the same gust for the whole shade. The rail stays fixed, the belly
// ripples between rail and hem and the weighted roll swings as one piece.
float Strength = saturate(length(Wind.xy)) * (1 - saturate(Reduced));
if (Strength < .0001 || Flex <= 0) return float3(0,0,0);
float2 Direction = Wind.xy / max(length(Wind.xy), .0001);
float2 Side = float2(-Direction.y, Direction.x);
float Along = dot(Position.xy, Direction) + PhaseOffset.x;
float Across = dot(Position.xy, Side) + PhaseOffset.y;
float Storm = smoothstep(.9, 1, Strength);
float Phase = AcWindGustFieldPhase(Along, Across, Time, Storm);
float Pressure = .32 + .82*AcWindDrive(Phase) - .31*Storm*AcWindRecoil(Phase);
float Swing = Strength * (6*Pressure + 10*sin(Phase-1.1));
float Ripple = Strength * (1-Flex) * 6*sin(2*Phase-4*Flex);
return Flex * float3(Direction * (Swing + Ripple), Swing*Swing*.004);
