// The same grain drives pigment and relief. Scale the dark cork in log
// luminance so it still catches grazing light under the canopy.
float3 N=normalize(Normal);
float3 X=ddx(P),Y=ddy(P);
float3 S=cross(Y,N),T=cross(N,X);
float D=dot(X,S);
float luminance=dot(Pigment,float3(.22,.71,.07));
float wood=step(1.5,UV.x);
float close=1-smoothstep(1.5,5.0,max(length(X),length(Y)));
float H=lerp(.7*luminance,.31*log2(.03+luminance),close)*wood;
float3 G=(S*ddx(H)+T*ddy(H))*sign(D)/max(abs(D),.0001);
// Clamp spurious gradients at silhouette and chart boundaries.
return normalize(N-wood*G*rsqrt(1+dot(G,G)*1.6));
