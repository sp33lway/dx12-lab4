// константный буфер b0
cbuffer cbPerObject : register(b0)
{
    float4x4 gWorld;
    float4x4 gWorldInvTranspose;
    float4x4 gWorldViewProj;

    float3 gEyePosW;
    float  gSpecularPower;

    float3 gLightDir;
    float  gSpecularStrength;

    float3 gLightColor;
    float  gPad0;

    float3 gAmbientColor;
    float  gPad1;
};

static const float3 gAlbedo = float3(0.9f, 0.45f, 0.3f);

struct VertexIn
{
    float3 PosL    : POSITION;
    float3 NormalL : NORMAL;
};

struct VertexOut
{Ы
    float4 PosH    : SV_POSITION;
    float3 PosW    : POSITION;
    float3 NormalW : NORMAL;
};

// VS: вершина в clip space
VertexOut VS(VertexIn vin)
{
    VertexOut vout;

    vout.PosW    = mul(float4(vin.PosL, 1.0f), gWorld).xyz;
    // нормаль на обратную транспонированную
    vout.NormalW = mul(vin.NormalL, (float3x3)gWorldInvTranspose);
    vout.PosH    = mul(float4(vin.PosL, 1.0f), gWorldViewProj);

    return vout;
}

// PS: освещение по Фонгу
float4 PS(VertexOut pin) : SV_TARGET
{
    // нормализуем после интерполяции
    float3 N = normalize(pin.NormalW);
    float3 L = normalize(-gLightDir);
    float3 V = normalize(gEyePosW - pin.PosW);
    float3 R = reflect(-L, N);

    // ambient
    float3 ambient  = gAmbientColor * gAlbedo;
    // diffuse (Ламберт)
    float  diff     = max(dot(N, L), 0.0f);
    float3 diffuse  = diff * gLightColor * gAlbedo;

    // specular (блик)
    float  spec     = (diff > 0.0f) ? pow(max(dot(R, V), 0.0f), gSpecularPower) : 0.0f;
    float3 specular = gSpecularStrength * spec * gLightColor;

    return float4(ambient + diffuse + specular, 1.0f);
}
