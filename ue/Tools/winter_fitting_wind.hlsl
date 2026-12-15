// Alpha 0..127 is flex. A suspended piece uses alpha 255 and carries
// its local hook and period in UV1/2, identical on the frame and wick.
float Strength = saturate(length(Wind.xy)) * (1 - saturate(Reduced));
float Mask = round(Weight * 255);
if (Strength < .0001 || Mask == 0) return float3(0,0,0);
float2 Direction = Wind.xy / max(length(Wind.xy), .0001);
float2 Side = float2(-Direction.y,Direction.x);
if (Mask >= 128)
{
    // A string can carry several drops. Offset them within the same mount.
    float Seed = MountPhase + dot(PivotXY, float2(.014,.022));
    float Beat = Time * (6.2831853/max(Swing.y,1.0)) + Seed;
    float Angle = Strength * (.026 + .104*sin(Beat)*(.90+.10*sin(.91*Time+Seed)));
    // Rotate in the vertical plane of the wind. Both the rise of the
    // far rim and the fall of the near rim matter on a wide lantern.
    float3 Arm = Vertex - Hook;
    float AlongArm = dot(Arm.xy,Direction);
    float S, C;
    sincos(Angle,S,C);
    return float3(Direction*((C-1)*AlongArm - S*Arm.z), S*AlongArm + (C-1)*Arm.z);
}
float2 Absolute = Position.xy;
float Along = dot(Absolute,Direction) + PhaseOffset.x;
float Across = dot(Absolute,Side) + PhaseOffset.y;
float Storm = smoothstep(.9,1,Strength);
float Phase = AcWindGustFieldPhase(Along,Across,Time,Storm);
float Pressure = .26 + .79*AcWindDrive(Phase) - .38*Storm*AcWindRecoil(Phase);
Pressure = lerp(Pressure,AcWindSnowDrive(Along,Across,Time),saturate(SnowWind));
float Flex = Mask/127.0;
float Ripple = sin(dot(Absolute,float2(.037,.021))-Time*6.1+Position.z*.049)
             + .47*sin(Time*9.7 + Position.z*.13);
float Flutter = Flex * Ripple;
return Strength * Flex * float3(Direction*(5.2*Pressure+.83*Flutter) +
    Side*(.61*sin(Phase-1.2)+1.26*Flutter), 1.43*Flutter);
