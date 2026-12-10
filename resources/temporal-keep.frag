/// the temporal anti-aliasing's picture, kept for the frame after: a pass cannot read the
/// texture it writes, so the picture is made into one and kept in another

out vec4 frag_color;

uniform sampler2D OE_temporal;

void main() {
  frag_color = texelFetch(OE_temporal, ivec2(gl_FragCoord.xy), 0);
}
