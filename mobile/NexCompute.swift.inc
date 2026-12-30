    private func compute(_ call: CAPPluginCall, _ data: String) {
        guard let args = object(data) else { fail(call,"FORMAT"); return }
        let product = call.getString("action") == "gpu.matmul"
        let values: [Float]
        let parameters: SIMD2<Float>
        let count: Int
        if product {
            guard let left = args["left"] as? [NSNumber],let right = args["right"] as? [NSNumber],
                  let rows = Int(args["rows"] as? String ?? ""),let cols = Int(args["cols"] as? String ?? ""),
                  let k = Int(args["inner"] as? String ?? ""),[rows,cols,k].allSatisfy({ (1...96).contains($0) }),
                  left.count == rows*k, right.count == cols*k else { fail(call,"RANGE"); return }
            count = rows*cols
            values = (left+right).map { $0.floatValue }
            parameters = SIMD2<Float>(Float(k), Float(cols))
        } else {
            guard let numbers = args["values"] as? [NSNumber],(1...16384).contains(numbers.count),
                  let scale = args["scale"] as? NSNumber,let bias = args["bias"] as? NSNumber else { fail(call,"RANGE"); return }
            values = numbers.map { $0.floatValue }
            parameters = SIMD2<Float>(scale.floatValue,bias.floatValue)
            count = values.count
        }
        DispatchQueue.global(qos: .userInitiated).async {
            let shader = """
            #include <metal_stdlib>
            using namespace metal;
            kernel void affine(device const float *v [[buffer(0)]], constant float2 &p [[buffer(1)]],
                               device float *out [[buffer(2)]], uint i [[thread_position_in_grid]]) {
                out[i] = v[i]*p.x+p.y;
            }
            kernel void product(device const float *v [[buffer(0)]], constant float2 &p [[buffer(1)]],
                                device float *out [[buffer(2)]], uint i [[thread_position_in_grid]],
                                uint total [[threads_per_grid]]) {
                uint inner = uint(p.x), cols = uint(p.y);
                uint row = i/cols, col = i%cols, offset = (total/cols)*inner;
                float sum = 0.0f;
                for(uint k=0; k<inner; ++k) sum+=v[row*inner+k]*v[offset+k*cols+col];
                out[i]=sum;
            }
            """
            guard let device = MTLCreateSystemDefaultDevice(),
                  let library = try? device.makeLibrary(source: shader, options: nil),
                  let fn = library.makeFunction(name: product ? "product":"affine"),
                  let pipeline = try? device.makeComputePipelineState(function: fn),
                  let queue = device.makeCommandQueue(), let buffer = queue.makeCommandBuffer(),
                  let memory = device.makeBuffer(bytes: values, length: values.count * 4, options: .storageModeShared),
                  let output = device.makeBuffer(length: count * 4, options: .storageModeShared),
                  let encoder = buffer.makeComputeCommandEncoder() else {
                self.fail(call, "UNAVAILABLE"); return
            }
            var params = parameters
            encoder.setComputePipelineState(pipeline)
            encoder.setBuffer(memory, offset: 0, index: 0)
            encoder.setBytes(&params, length: MemoryLayout.size(ofValue: params), index: 1)
            encoder.setBuffer(output,offset:0,index:2)
            encoder.dispatchThreads(MTLSize(width: count, height: 1, depth: 1),
                threadsPerThreadgroup: MTLSize(width: min(pipeline.threadExecutionWidth, count), height: 1, depth: 1))
            encoder.endEncoding()
            buffer.addCompletedHandler { done in
                guard done.status == .completed else { self.fail(call,"GPU"); return }
                let result = Array(UnsafeBufferPointer(start: output.contents().assumingMemoryBound(to: Float.self), count: count))
                guard result.allSatisfy({$0.isFinite}) else { self.fail(call, "RANGE"); return }
                self.ok(call, ["values":result.map(Double.init), "backend":"Metal", "renderer":device.name])
            }
            buffer.commit()
        }
    }
