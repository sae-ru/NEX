"""Generate a fixed, synthetic vision workload, with the same weights for both exports."""
import hashlib
import json
from pathlib import Path
import torch
from torch import nn

def main():
    torch.manual_seed(2347)
    torch.set_num_threads(1)
    model = nn.Sequential(nn.Conv2d(3, 64, 3, padding=1), nn.ReLU(),
                          *[nn.Sequential(nn.Conv2d(64, 64, 3, padding=1), nn.ReLU())
                            for _ in range(12)],
                          nn.AdaptiveAvgPool2d(1), nn.Flatten(), nn.Linear(64, 16)).eval()
    x = torch.rand(1,3,64,64)
    for k, frame in enumerate((x, 1-x)):
        Path('x'+str(k)).write_bytes(frame.numpy().astype('<f4').tobytes())
    torch.jit.trace(model, x).save('vision.pt')
    torch.onnx.export(model, x, 'vision.onnx', input_names=['X'], output_names=['Y'],
                      opset_version=17)
    for name in ('vision.pt','vision.onnx'):
        spec = dict(schema='nex.model-artifact/1', id='vision64', precision='vendor',
                    sha256=hashlib.sha256(Path(name).read_bytes()).hexdigest(),
                    inputs=[dict(name='X', shape=list(x.shape), dtype='f32')],
                    outputs=[dict(name='Y', shape=[1,16], dtype='f32')])
        Path(name+'.json').write_text(json.dumps(spec, indent=2))

if __name__ == '__main__':
    main()
