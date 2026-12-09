// Blends up to 15 frames of the history array into one, each with its weight.

cbuffer Blend : register(b0) {
    float4 weights[4];  // weight k is weights[k / 4][k % 4]
    uint4  slices[4];   // the history slice for weight k, likewise
    uint   count;
    float  gamma;       // 1: blend the stored values; above 1: blend in pow(value, gamma)
};

Texture2DArray<float4> history : register(t0);

float4 VSMain(uint id : SV_VertexID) : SV_Position {
    // One triangle covering the target.
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PSMain(float4 pos : SV_Position) : SV_Target {
    const int2 xy  = int2(pos.xy);
    float3     sum = 0;
    [loop] for (uint k = 0; k < count; ++k) {
        const float3 c = history.Load(int4(xy, slices[k / 4][k % 4], 0)).rgb;
        sum += weights[k / 4][k % 4] * (gamma == 1 ? c : pow(saturate(c), gamma));
    }
    return float4(gamma == 1 ? sum : pow(saturate(sum), 1 / gamma), 1);
}
