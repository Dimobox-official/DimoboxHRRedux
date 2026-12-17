// Hard Reset Redux VR: second eye from depth (ReShade FX, standalone).
//
// Redux writes standard perspective depth (D24S8, cleared to 1, far plane far
// away), so distance is K / (1 - d). Calibrated on the first level's floor
// (see stereo/README.md), the disparity between the eyes in pixels is
//     0.5088 * BUFFER_HEIGHT * (1 - d)
// for a 64 mm IPD and a 1.70 m eye height, independent of FOV and near plane.
// Each eye shifts surfaces by half of that and the image is rebuilt by
// marching along the row from the largest offset down, so near surfaces win.

uniform int Mode <
	ui_type = "combo";
	ui_items = "Side-by-side (half width)\0Red/cyan anaglyph\0Left eye\0Right eye\0Disparity map\0";
	ui_label = "Output";
> = 0;

uniform float Separation <
	ui_type = "slider"; ui_min = 0.0; ui_max = 3.0; ui_step = 0.05;
	ui_label = "Separation (1 = calibrated 64 mm)";
> = 1.0;

uniform float MaxDisparityPx <
	ui_type = "slider"; ui_min = 8.0; ui_max = 200.0; ui_step = 1.0;
	ui_label = "Max disparity, px (flattens the game's own weapon)";
> = 70.0;

uniform float HudDisparityPx <
	ui_type = "slider"; ui_min = 0.0; ui_max = 40.0; ui_step = 0.5;
	ui_label = "HUD ring disparity, px (HUD is written at depth 0)";
> = 6.0;

#define HRVR_STEPS 64
#define HRVR_DISPARITY_PER_ROW 0.5088

texture HRVR_BackBufferTex : COLOR;
sampler HRVR_BackBuffer { Texture = HRVR_BackBufferTex; };
texture HRVR_DepthTex : DEPTH;
sampler HRVR_Depth { Texture = HRVR_DepthTex; MinFilter = POINT; MagFilter = POINT; MipFilter = POINT; };

// Full disparity between the eyes at uv, in uv units of the source frame.
float disparity(float2 uv)
{
	float d = tex2Dlod(HRVR_Depth, float4(uv, 0, 0)).x;
	float px = d <= 1e-6 ? HudDisparityPx
	                     : min(Separation * HRVR_DISPARITY_PER_ROW * BUFFER_HEIGHT * (1.0 - d), MaxDisparityPx);
	return px * BUFFER_RCP_WIDTH;
}

// side = +1 for the left eye (scene shifts right), -1 for the right eye.
float3 eye(float2 uv, float side)
{
	float k = 0.5 * side;
	float maxd = MaxDisparityPx * BUFFER_RCP_WIDTH;
	float t_prev = maxd;
	float f_prev = -1.0;
	[loop]
	for (int i = 0; i <= HRVR_STEPS; i++)
	{
		float t = maxd * (1.0 - float(i) / HRVR_STEPS);
		float f = disparity(float2(uv.x - k * t, uv.y)) - t;
		if (f >= 0.0)
		{
			// The surface at this offset reaches the pixel: refine the crossing.
			float hit = i == 0 ? t : t_prev + (t - t_prev) * (-f_prev) / (f - f_prev);
			return tex2Dlod(HRVR_BackBuffer, float4(uv.x - k * hit, uv.y, 0, 0)).rgb;
		}
		t_prev = t;
		f_prev = f;
	}
	return tex2Dlod(HRVR_BackBuffer, float4(uv, 0, 0)).rgb;
}

void HRVR_FullscreenVS(uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD)
{
	uv = float2(id == 2 ? 2.0 : 0.0, id == 1 ? 2.0 : 0.0);
	pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}

float4 HRVR_StereoPS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
	if (Mode == 0)
		return float4(uv.x < 0.5 ? eye(float2(uv.x * 2.0, uv.y), 1.0) : eye(float2(uv.x * 2.0 - 1.0, uv.y), -1.0), 1.0);
	if (Mode == 1)
	{
		float3 l = eye(uv, 1.0), r = eye(uv, -1.0);
		return float4(dot(l, float3(0.299, 0.587, 0.114)), r.g, r.b, 1.0);
	}
	if (Mode == 2)
		return float4(eye(uv, 1.0), 1.0);
	if (Mode == 3)
		return float4(eye(uv, -1.0), 1.0);
	return float4(sqrt(saturate(disparity(uv) * BUFFER_WIDTH / MaxDisparityPx)).xxx, 1.0);
}

technique HRVR_Stereo < ui_label = "HRVR stereo (second eye from depth)"; >
{
	pass
	{
		VertexShader = HRVR_FullscreenVS;
		PixelShader = HRVR_StereoPS;
	}
}
