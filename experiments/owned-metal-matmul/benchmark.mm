// Compare the exact kernels embedded in the shipped Metal worker.
// GPU timestamps cover resident dispatches. Inputs and outputs are checked
// against a scalar signed oracle outside each timed command buffer.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

static void require(bool ok, const char *reason) {
  if (!ok) { std::fprintf(stderr,"%s\n",reason); std::exit(1); }
}

int main(int argc, char **argv) {
  @autoreleasepool {
    require(argc==2,"usage: benchmark /path/to/worker.mm");
    NSError *error=nil;
    NSString *worker=[NSString stringWithContentsOfFile:[NSString stringWithUTF8String:argv[1]]
                                             encoding:NSUTF8StringEncoding error:&error];
    require(worker!=nil,"failed to read worker");
    NSArray *sources=[worker componentsSeparatedByString:@"R\"MSL("];
    require(sources.count==2,"expected one embedded shader");
    NSString *source=[[sources[1] componentsSeparatedByString:@")MSL\""] firstObject];
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();
    require(device!=nil,"no Metal GPU available");
    id<MTLCommandQueue> queue=[device newCommandQueue];
    id<MTLLibrary> lib=[device newLibraryWithSource:source options:nil error:&error];
    if (!lib) { NSLog(@"%@",error); return 2; }
    auto create=[&](NSString *name){
      id<MTLFunction> kernel=[lib newFunctionWithName:name];
      require(kernel!=nil,"missing Metal kernel");
      id<MTLComputePipelineState> pipeline=[device newComputePipelineStateWithFunction:kernel error:nil];
      require(pipeline!=nil,"pipeline creation failed");
      return pipeline;
    };
    auto scalar=create(@"exact_matmul");
    auto tiled=create(@"tiled_matmul");
    require(tiled.maxTotalThreadsPerThreadgroup>=256,"16 by 16 groups unavailable");
    constexpr unsigned m=512,k=512,n=512, batch=4;
    const uint32_t sizes[]={m,k,n,m*n};
    auto allocate=[&](NSUInteger size){
      auto memory=[device newBufferWithLength:size options:MTLResourceStorageModeShared];
      require(memory!=nil,"could not allocate Metal buffer");
      return memory;
    };
    auto a=allocate(m*k), b=allocate(k*n), c=allocate(m*n*4), flags=allocate(m*n);
    std::mt19937 rng(42102);
    auto left=static_cast<int8_t*>(a.contents), right=static_cast<int8_t*>(b.contents);
    for(unsigned i=0;i<m*k;++i) left[i]=int(rng()%256)-128;
    for(unsigned i=0;i<k*n;++i) right[i]=int(rng()%256)-128;
    std::vector<int32_t> expected(m*n);
    for(unsigned i=0;i<m;++i) for(unsigned j=0;j<k;++j) for(unsigned col=0;col<n;++col)
      expected[i*n+col]+=int(left[i*k+j])*int(right[j*n+col]);
    auto run=[&](bool useTiles){
      @autoreleasepool {
        std::memset(flags.contents,255,m*n);
        std::memset(c.contents,255,m*n*4);
        auto commands=[queue commandBuffer];
        auto encoder=[commands computeCommandEncoder];
        auto chosen=useTiles?tiled:scalar;
        [encoder setComputePipelineState:chosen];
        [encoder setBuffer:a offset:0 atIndex:0];
        [encoder setBuffer:b offset:0 atIndex:1];
        [encoder setBuffer:c offset:0 atIndex:2];
        [encoder setBuffer:flags offset:0 atIndex:3];
        [encoder setBytes:sizes length:sizeof(sizes) atIndex:4];
        auto width=std::min(chosen.threadExecutionWidth,chosen.maxTotalThreadsPerThreadgroup);
        for(unsigned i=0;i<batch;++i){
          if(useTiles)
            [encoder dispatchThreadgroups:MTLSizeMake(n/16,m/16,1) threadsPerThreadgroup:MTLSizeMake(16,16,1)];
          else
            [encoder dispatchThreadgroups:MTLSizeMake((m*n+width-1)/width,1,1) threadsPerThreadgroup:MTLSizeMake(width,1,1)];
        }
        [encoder endEncoding];
        [commands commit];
        [commands waitUntilCompleted];
        require(commands.status==MTLCommandBufferStatusCompleted,"Metal command failed");
        require(std::memcmp(expected.data(),c.contents,m*n*4)==0,"matrix mismatch");
        const auto statuses=static_cast<const uint8_t*>(flags.contents);
        require(std::all_of(statuses,statuses+m*n,[](uint8_t v){return v==0;}),"invalid overflow flag");
        double us=(commands.GPUEndTime-commands.GPUStartTime)*1e6/batch;
        require(us>0,"GPU timestamps unavailable");
        return us;
      }
    };
    run(false);
    run(true);
    std::printf("{\"schema\":\"nex.metal-matmul/1\",\"device\":\"%s\",\"shape\":[512,512,512],"
                "\"batch\":%u,\"matched\":true,\"trials_us\":[",device.name.UTF8String,batch);
    for(unsigned trial=0;trial<30;++trial){
      const bool first=rng()&1;
      const double x=run(first),y=run(!first);
      std::printf("%s{\"original\":%.8f,\"tiled\":%.8f}", trial?",":"", first?y:x, first?x:y);
    }
    std::puts("]}");
  }
}
