// Written for the test in run.sh; not from any game.
Texture2D rsx_tex[2] : register(t0);
SamplerState rsx_samp[2] : register(s0);
struct PSInput {
    float4 position : SV_POSITION; float4 col0 : COLOR0; float4 col1 : COLOR1;
    float4 fog : FOG;
    float4 tc0:TEXCOORD0; float4 tc1:TEXCOORD1; float4 tc2:TEXCOORD2; float4 tc3:TEXCOORD3;
};
#ifdef RSX_FRAGCOORD_W_IS_RCP
#define _rsx_inv_w(p) ((p).w)
#else
#define _rsx_inv_w(p) (1.0 / (p).w)
#endif
cbuffer PSConstants : register(b1) {
    float4 fp_constants[4];
    float4 fp_alpha;
};
struct PSOutput {
    float4 t0 : SV_TARGET0;
};
PSOutput main(PSInput input) {
    float4 normal = input.tc1 * _rsx_inv_w(input.position);
    float4 light = (float4)saturate(dot(normalize(normal.xyz), fp_constants[0].xyz));
    float4 r_0 = rsx_tex[0].Sample(rsx_samp[0], input.tc2.xy) * light * saturate(input.col0);
    r_0.x = exp2(log2(abs(normal.z)) * fp_constants[1].x);
    r_0.y = exp2(r_0.x) + input.tc0.x * _rsx_inv_w(input.position);
    PSOutput _out;
    _out.t0 = r_0;
    return _out;
}
