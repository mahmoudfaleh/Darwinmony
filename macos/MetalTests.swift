import MetalKit
@main struct MetalTests {
    @MainActor static func checkPowerKey(){
        let screen=MetalScreen(desktop:false)!
        var fds:[Int32]=[-1,-1]
        precondition(socketpair(AF_UNIX,SOCK_STREAM,0,&fds)==0)
        screen.socketFD=fds[0]
        defer { screen.finish(); close(fds[0]); close(fds[1]) }
        func key(_ type:NSEvent.EventType)->NSEvent {
            NSEvent.keyEvent(with:type,location:.zero,modifierFlags:[],timestamp:1,
                             windowNumber:0,context:nil,characters:"",charactersIgnoringModifiers:"",
                             isARepeat:false,keyCode:111)!
        }
        screen.keyDown(with:key(.keyDown))
        screen.keyDown(with:key(.keyDown))
        screen.keyUp(with:key(.keyUp))
        var data=[Int32](repeating:0,count:16)
        precondition(recv(fds[1],&data,64,MSG_DONTWAIT)==64)
        precondition(data==[1,1,116,1,1,0,0,0,1,1,116,0,1,0,0,0])
        print("F12 power key passed")
    }
    @MainActor static func main(){
        checkPowerKey()
        let pending=PendingFrame()
        precondition(pending.offer([]))
        precondition(!pending.offer([GuestLayer(fields:[],data:Data())]))
        precondition(pending.take()?.count==1 && pending.take()==nil)
        precondition(pending.offer([]))
        print("Newest pending frame and rescheduling passed")
        let gpu=MTLCreateSystemDefaultDevice()!
        let r=LayerRenderer(gpu)!
        print("Metal compositor on",gpu.name)
        let texDesc=MTLTextureDescriptor.texture2DDescriptor(pixelFormat:.bgra8Unorm,width:2,height:2,mipmapped:false)
        texDesc.usage = [.renderTarget,.shaderRead]
        texDesc.storageMode = .shared
        let tex=gpu.makeTexture(descriptor:texDesc)!
        let rows:[UInt32]=[0xff0000ff,0xff00ff00,0,0,0xffff0000,0xffffffff,0,0]
        let bytes=rows.withUnsafeBytes {Data($0)}
        func check(_ layers:[GuestLayer],_ expected:[UInt32]){
            let cmd=r.render(layers,size:SIMD2(2,2),target:tex)!
            cmd.waitUntilCompleted()
            precondition(cmd.status == .completed)
            var output=[UInt32](repeating:0,count:4)
            output.withUnsafeMutableBytes { tex.getBytes($0.baseAddress!,bytesPerRow:8,from:MTLRegionMake2D(0,0,2,2),mipmapLevel:0) }
            precondition(output==expected,"Unexpected output \(output)")
        }
        let red:UInt32=0xffff0000,green:UInt32=0xff00ff00,blue:UInt32=0xff0000ff,white:UInt32=0xffffffff
        let field:[UInt32]=[2,0,Float(1).bitPattern,0,0,0,2,2,0,0,2,2,2,2,16,12]
        let base=GuestLayer(fields:field,data:bytes)
        check([base],[red,green,blue,white])
        var turn=field
        turn[0]=6
        check([GuestLayer(fields:turn,data:bytes)],[blue,red,white,green])
        var crop=field
        crop[8]=1;crop[9]=1;crop[10]=1;crop[11]=1
        crop[6]=1;crop[7]=1
        check([base,GuestLayer(fields:crop,data:bytes)],[white,green,blue,white])
        let overlay=GuestLayer(fields:[3,0xff000000,Float(1).bitPattern,0,0,0,1,1,0,0,0,0,0,0,0,0],data:Data())
        check([base,overlay],[0xff000000,green,blue,white])
        // Use the same socket receiver as the VM, with the two actual pitches.
        let surfaces=SurfacePool(gpu)
        for w in [720,1600] {
            var fds:[Int32]=[-1,-1]
            precondition(socketpair(AF_UNIX,SOCK_STREAM,0,&fds)==0)
            defer {close(fds[0]);close(fds[1])}
            var size:Int32=65536
            let len=socklen_t(MemoryLayout<Int32>.size)
            precondition(setsockopt(fds[0],SOL_SOCKET,SO_SNDBUF,&size,len)==0)
            precondition(setsockopt(fds[1],SOL_SOCKET,SO_RCVBUF,&size,len)==0)
            let width=UInt32(w)
            let header:[UInt32]=[0x444d3031,width,2,1,2,0,Float(1).bitPattern,0,0,0,2,2,0,0,2,2,width,2,width*4,12]
            var pixels=[UInt32](repeating:0,count:w*2)
            pixels[0]=rows[0];pixels[1]=rows[1];pixels[w]=rows[4];pixels[w+1]=rows[5]
            for _ in 0..<5 {
                header.withUnsafeBytes{precondition(write(fds[0],$0.baseAddress!,$0.count)==$0.count)}
                pixels.withUnsafeBytes{precondition(write(fds[0],$0.baseAddress!,$0.count)==$0.count)}
                let frame=GuestLayer.receive(fds[1],width:w,height:2,pool:surfaces)!
                check(frame,[red,green,blue,white])
                print("Metal",w,"direct GPU surface",frame[0].shared != nil)
            }
        }
        // Exercise the motion pipeline and its queue using a known fade.
        for (w,h) in [(384,768),(896,560)] {
            func solid(_ value:Int32)->GuestLayer {
                let t=surfaces.acquire(w,h,w*4)!
                memset(t.buffer!.contents(),value,w*h*4)
                return GuestLayer(fields:[2,0,Float(1).bitPattern,1,0,0,UInt32(w),UInt32(h),0,0,UInt32(w),UInt32(h),UInt32(w),UInt32(h),UInt32(w*4),12],data:Data(),shared:t)
            }
            let first=solid(30),last=solid(70)
            var q=MotionQueue()
            q.push([first],at:0)
            q.push([last],at:0.02)
            let mid=q.sample(at:0.035)!
            precondition(abs(mid.phase-0.5)<0.001)
            let cmd=r.render(mid.frame,size:SIMD2(Float(w),Float(h)),target:tex,previous:mid.previous,phase:mid.phase)!
            cmd.waitUntilCompleted()
            precondition(cmd.status == .completed)
            var pixel:UInt32=0
            tex.getBytes(&pixel,bytesPerRow:4,from:MTLRegionMake2D(0,0,1,1),mipmapLevel:0)
            precondition(pixel==0xff323232)
            precondition(q.sample(at:0.05)?.previous==nil && q.drained)
            q.push([first],at:1)
            precondition(q.sample(at:1)?.previous==nil)
            print("Motion midpoint and stall handling passed",w,h)
        }
        // Sparse updates must preserve untouched blocks across submissions.
        let queue=FrameRestore()
        var output=[UInt32](repeating:0,count:1024)
        func update(_ ids:[UInt32],_ value:UInt32)->Bool {
            var packet=Data()
            for id in ids {
                let words=[id]+Array(repeating:value,count:256)
                packet.append(words.withUnsafeBytes {Data($0)})
            }
            return output.withUnsafeMutableBytes { queue.decode(packet,32,32,$0.baseAddress!) }
        }
        precondition(update([0,3],11))
        precondition(output[0]==11 && output[256]==0 && output[1023]==11)
        precondition(update([1],17) && update([],0))
        precondition(output[0]==11 && output[256]==17 && output[512]==0 && output[1023]==11)
        precondition(!update([4],0) && !update([1,1],0))
        print("Sparse display updates and invalid block rejection passed")
        print("Color channels, row padding, rotation, crop and solid overlay passed")
    }
}
