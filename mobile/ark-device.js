  // ArkWeb can execute the vertex pipeline on devices without compute shaders.
  function webglCompute({values, scale, bias, rows, inner, cols, left, right}) {
    const gl = document.createElement('canvas').getContext('webgl2');
    if (!gl) fail('UNAVAILABLE');
    const p = gl.createProgram(), buffers = [], shaders = [], textures = [];
    try {
      function attach(kind, source) {
        const shader = gl.createShader(kind);
        shaders.push(shader);
        gl.shaderSource(shader, source);
        gl.compileShader(shader);
        if (!gl.getShaderParameter(shader,gl.COMPILE_STATUS)) fail('GPU');
        gl.attachShader(p,shader);
      }
      attach(gl.VERTEX_SHADER, left ?
        '#version 300 es\nuniform highp sampler2D a; uniform highp sampler2D b; uniform int cols; uniform int inner; out float y; void main(){int i=gl_VertexID/cols;int j=gl_VertexID%cols;y=0.;for(int k=0;k<inner;k++)y+=texelFetch(a,ivec2(k,i),0).r*texelFetch(b,ivec2(j,k),0).r;gl_Position=vec4(0.,0.,0.,1.);gl_PointSize=1.;}' :
        '#version 300 es\nlayout(location=0) in float x; uniform float k; uniform float b; out float y; void main(){y=x*k+b; gl_Position=vec4(0.,0.,0.,1.);gl_PointSize=1.;}');
      attach(gl.FRAGMENT_SHADER, '#version 300 es\nprecision mediump float; out vec4 c; void main(){c=vec4(0.);}');
      gl.transformFeedbackVaryings(p,['y'],gl.INTERLEAVED_ATTRIBS);
      gl.linkProgram(p);
      if (!gl.getProgramParameter(p,gl.LINK_STATUS)) fail('GPU');
      gl.useProgram(p);
      const output = gl.createBuffer();
      buffers.push(output);
      if (left) {
        const texture = (slot,name,data,w,h) => {
          const tex = gl.createTexture();
          textures.push(tex);
          gl.activeTexture(gl.TEXTURE0+slot);
          gl.bindTexture(gl.TEXTURE_2D,tex);
          gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.NEAREST);
          gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.NEAREST);
          gl.texImage2D(gl.TEXTURE_2D,0,gl.R32F,+w,+h,0,gl.RED,gl.FLOAT,new Float32Array(data));
          gl.uniform1i(gl.getUniformLocation(p,name),slot);
        };
        texture(0,'a',left,inner,rows);
        texture(1,'b',right,cols,inner);
        gl.uniform1i(gl.getUniformLocation(p,'inner'),+inner);
        gl.uniform1i(gl.getUniformLocation(p,'cols'),+cols);
      } else {
        gl.uniform1f(gl.getUniformLocation(p,'k'),scale);
        gl.uniform1f(gl.getUniformLocation(p,'b'),bias);
        const input = gl.createBuffer();
        buffers.push(input);
        gl.bindBuffer(gl.ARRAY_BUFFER,input);
        gl.bufferData(gl.ARRAY_BUFFER,new Float32Array(values),gl.STATIC_DRAW);
        gl.enableVertexAttribArray(0);
        gl.vertexAttribPointer(0,1,gl.FLOAT,false,0,0);
      }
      const result = new Float32Array(left ? rows*cols : values.length);
      gl.bindBuffer(gl.TRANSFORM_FEEDBACK_BUFFER,output);
      gl.bufferData(gl.TRANSFORM_FEEDBACK_BUFFER,result.byteLength,gl.STREAM_READ);
      gl.bindBufferBase(gl.TRANSFORM_FEEDBACK_BUFFER,0,output);
      gl.enable(gl.RASTERIZER_DISCARD);
      gl.beginTransformFeedback(gl.POINTS);
      gl.drawArrays(gl.POINTS,0,result.length);
      gl.endTransformFeedback();
      gl.disable(gl.RASTERIZER_DISCARD);
      gl.getBufferSubData(gl.TRANSFORM_FEEDBACK_BUFFER,0,result);
      if (gl.getError() !== gl.NO_ERROR || gl.isContextLost()) fail('GPU');
      const debug = gl.getExtension('WEBGL_debug_renderer_info');
      const renderer = gl.getParameter(debug ? debug.UNMASKED_RENDERER_WEBGL : gl.RENDERER);
      return {value:{backend:'WebGL2', renderer, values:Array.from(result)}};
    } finally {
      buffers.forEach(b => gl.deleteBuffer(b));
      textures.forEach(t => gl.deleteTexture(t));
      shaders.forEach(s => gl.deleteShader(s));
      gl.deleteProgram(p);
      gl.getExtension('WEBGL_lose_context')?.loseContext();
    }
  }
  function harmonyCall(req) {
    if (req.action.startsWith('gpu.')) return webglCompute(JSON.parse(req.data));
    const native = window.NexArk;
    if (!native) fail('UNAVAILABLE');
    const ticket = crypto.getRandomValues(new Uint32Array(4)).join('-');
    if (!native.begin(ticket, req.action, req.data)) fail('BUSY');
    return new Promise((resolve,reject) => {
      let timer;
      req.abort = () => {
        clearTimeout(timer);
        native.stop(ticket);
        reject({code:'E_MOBILE_CANCELLED'});
      };
      function poll() {
        try {
          const data = native.take(ticket);
          if (!data) { timer = setTimeout(poll,80); return; }
          resolve(JSON.parse(data));
        } catch (e) { reject(e); }
      }
      poll();
    });
  }
