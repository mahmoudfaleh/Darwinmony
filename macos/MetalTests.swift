import MetalKit
@main struct MetalTests {
    static func main(){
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
        print("Color channels, row padding, rotation, crop and solid overlay passed")
    }
}
