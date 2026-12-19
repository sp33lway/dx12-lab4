// Phong lighting: ambient + diffuse (Lambert) + specular (reflect(-L, N) . V)^p

cbuffer cbPerObject : register(b0)
{
    float4x4 gWorld;              // object -> world
    float4x4 gWorldInvTranspose;  // for transforming normals
    float4x4 gWorldViewProj;      // object -> clip space

    float3 gEyePosW;              // camera position in world space
    float  gSpecularPower;        // shininess

    float3 gLightDir;             // direction the light travels (directional light)
    float  gSpecularStrength;

    float3 gLightColor;
    float  gPad0;

    float3 gAmbientColor;
    float  gPad1;
};

struct VertexIn
{
    float3 PosL    : POSITION;
    float3 NormalL : NORMAL;
    float4 Color   : COLOR;
};

struct VertexOut
{
    float4 PosH    : SV_POSITION;
    float3 PosW    : POSITION;
    float3 NormalW : NORMAL;
    float4 Color   : COLOR;
};

VertexOut VS(VertexIn vin)
{
    VertexOut vout;

    vout.PosW    = mul(float4(vin.PosL, 1.0f), gWorld).xyz;
    vout.NormalW = mul(vin.NormalL, (float3x3)gWorldInvTranspose);
    vout.PosH    = mul(float4(vin.PosL, 1.0f), gWorldViewProj);
    vout.Color   = vin.Color;

    return vout;
}

float4 PS(VertexOut pin) : SV_TARGET
{
    // Interpolation can denormalize the normal, so normalize per pixel.
    float3 N = normalize(pin.NormalW);
    float3 L = normalize(-gLightDir);              // surface -> light
    float3 V = normalize(gEyePosW - pin.PosW);     // surface -> eye
    float3 R = reflect(-L, N);                     // reflected light direction

    float3 albedo = pin.Color.rgb;

    float3 ambient  = gAmbientColor * albedo;
    float  diff     = max(dot(N, L), 0.0f);
    float3 diffuse  = diff * gLightColor * albedo;

    // No highlight on faces turned away from the light.
    float  spec     = (diff > 0.0f) ? pow(max(dot(R, V), 0.0f), gSpecularPower) : 0.0f;
    float3 specular = gSpecularStrength * spec * gLightColor;

    return float4(ambient + diffuse + specular, pin.Color.a);
}
