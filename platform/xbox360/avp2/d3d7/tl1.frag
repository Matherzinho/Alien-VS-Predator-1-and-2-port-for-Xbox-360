#version 450
// avp360: versao curta de tl.frag (ver fast_stage.h): 1 textura(s), sem teste de alfa.
layout(location = 0) in vec4 v_diffuse;
layout(location = 1) in vec4 v_specular;
layout(location = 2) in vec4 v_uv;
layout(location = 3) in float v_fog;
layout(location = 0) out vec4 o_color;
layout(set = 0, binding = 0) uniform sampler2D u_tex0;
layout(push_constant) uniform Stages { vec4 c[6]; } st;

void main()
{
	vec4 t0 = texture(u_tex0, v_uv.xy);
	vec4 cur = clamp(mix(vec4(1.0), v_diffuse, st.c[0]) * (st.c[1] * t0 + st.c[2]), 0.0, 1.0);
	cur.rgb += st.c[5].x * v_specular.rgb;
	cur.rgb = mix(st.c[3].rgb, cur.rgb, clamp(v_fog, 0.0, 1.0));
	o_color = clamp(cur, 0.0, 1.0);
}
