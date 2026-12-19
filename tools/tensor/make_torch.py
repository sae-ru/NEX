"""Optional test fixture generator. The native SDK never imports torch."""
from pathlib import Path
import sys

import torch


class Product(torch.nn.Module):
    def __init__(self):
        super().__init__()
        self.register_buffer("factor", torch.arange(1, 7, dtype=torch.float32).reshape(3, 2))

    def forward(self, x):
        return x * self.factor


if __name__ == "__main__":
    folder = Path(sys.argv[1])
    folder.mkdir(parents=True, exist_ok=True)
    traced = torch.jit.trace(Product().eval(), torch.ones(3, 2))
    traced.save(str(folder / "model.pt"))
