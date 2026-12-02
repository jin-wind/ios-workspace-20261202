/* Host synthetic fixtures through the REAL camera_device.c render_piece/deliver
 * and REAL camera_isp.c, real CoreVideo pools, libdispatch, ImageIO JPEG/EXIF.
 * No phone, no device_create/worker, no Metal/CoreImage, no real-photo claim. */
#include <CoreVideo/CoreVideo.h>
static int fail_lock;
static CVReturn checked_lock(CVPixelBufferRef p, CVPixelBufferLockFlags flags)
{
    if (fail_lock) { fail_lock=0; return kCVReturnError; }
    return CVPixelBufferLockBaseAddress(p,flags);
}
#define CVPixelBufferLockBaseAddress checked_lock
#ifndef DEVICE_SOURCE
#define DEVICE_SOURCE "camera_device.c"
#endif
#include DEVICE_SOURCE
#undef CVPixelBufferLockBaseAddress
#include <ImageIO/ImageIO.h>
#include <CoreGraphics/CoreGraphics.h>

static unsigned tests, failures;
static const char *tuning_path;
#define CHECK(ok, ...) do { tests++; if(!(ok)) { failures++; fprintf(stderr,"FAIL: "); fprintf(stderr,__VA_ARGS__); fputc('\n',stderr); } } while(0)
static uint64_t digest(const void *v,size_t n)
{
    const uint8_t *p=v;uint64_t h=14695981039346656037ull;
    for(size_t i=0;i<n;i++) h=(h^p[i])*1099511628211ull;
    return h;
}
static uint8_t *make_raw(struct hakios_camera_frame *f,unsigned w,unsigned h)
{
    *f=(struct hakios_camera_frame){.header_bytes=sizeof(*f),.width=w,.height=h,.stride=w/4*5+64,.format=1,.bayer=3,.black=64,.sensor=1};
    memcpy(f->magic,HAKIOS_CAMERA_MAGIC,8);
    uint8_t *raw=malloc((size_t)f->stride*h); memset(raw,0xdc,(size_t)f->stride*h);
    /* Unequal luma and chroma, asymmetric within each quadrant, no symmetry can
     * hide a mirror, Cb/Cr swap, half-height or missing stripe. BGGR is fixed. */
    static const unsigned rgb[4][3]={{650,120,80},{90,570,150},{100,190,730},{580,470,90}};
    for(unsigned y=0;y<h;y++) for(unsigned x=0;x<w;x+=4) {
        unsigned v[4];
        for(unsigned i=0;i<4;i++) {
            unsigned xx=x+i,q=(y>=h/2)*2+(xx>=w/2),c=(y&1)?((xx&1)?0:1):((xx&1)?1:2);
            unsigned mark=((xx*7/w)+(y*11/h))%3*5;
            float illuminant=tuning_path?(c==0?1/2.1f:c==2?1/1.36f:1):1;
            v[i]=64+(unsigned)((rgb[q][c]+mark)*illuminant+.5f);
        }
        uint8_t *p=raw+(size_t)y*f->stride+x/4*5;
        for(int i=0;i<4;i++)p[i]=v[i]>>2;
        p[4]=(v[0]&3)|((v[1]&3)<<2)|((v[2]&3)<<4)|((v[3]&3)<<6);
    }
    return raw;
}

struct surface {CVPixelBufferRef pb;uint8_t *alloc[2],*p[2];size_t stride[2],size[2];unsigned w,h,pf;uint8_t poison;};
static struct surface surface(unsigned w,unsigned h,unsigned pf,uint8_t poison)
{
    struct surface s={.w=w,.h=h,.pf=pf,.poison=poison};
    unsigned planes=pf==PF_BGRA?1:2;
    for(unsigned i=0;i<planes;i++) {
        s.stride[i]=(pf==PF_BGRA?w*4:w)+64+i*32;
        s.size[i]=s.stride[i]*(i?h/2:h);
        s.alloc[i]=malloc(s.size[i]+128);memset(s.alloc[i],poison,s.size[i]+128);s.p[i]=s.alloc[i]+64;
    }
    CVReturn e;
    if(pf==PF_BGRA) e=CVPixelBufferCreateWithBytes(NULL,w,h,pf,s.p[0],s.stride[0],NULL,NULL,NULL,&s.pb);
    else {
        void *base[]={s.p[0],s.p[1]};size_t widths[]={w,w/2},heights[]={h,h/2};
        e=CVPixelBufferCreateWithPlanarBytes(NULL,w,h,pf,NULL,0,2,base,widths,heights,s.stride,NULL,NULL,NULL,&s.pb);
    }
    if(e||!s.pb){fprintf(stderr,"CV surface create %d\n",e);exit(2);}return s;
}
static void dispose(struct surface *s)
{CVPixelBufferRelease(s->pb);free(s->alloc[0]);free(s->alloc[1]);}
static void render(struct surface *s,const struct isp *isp,const struct hakios_camera_frame *f,const uint8_t *raw,bool still,unsigned pieces)
{
    struct render_job j={isp,f,raw,s->pb,s->pf,s->w,s->h,pieces,still&&s->pf!=PF_BGRA};
    CVPixelBufferLockBaseAddress(s->pb,0);
    dispatch_apply_f(pieces,dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE,0),&j,render_piece);
    CVPixelBufferUnlockBaseAddress(s->pb,0);
}
static uint64_t active_hash(const struct surface *s)
{
    uint64_t hash=0;
    for(unsigned p=0;p<(s->pf==PF_BGRA?1:2);p++) for(unsigned y=0;y<(p?s->h/2:s->h);y++)
        hash=hash*0x100000001b3ull^digest(s->p[p]+y*s->stride[p],s->pf==PF_BGRA?s->w*4:s->w);
    return hash;
}
static void guards(const struct surface *s)
{
    unsigned bad=0;
    for(unsigned p=0;p<(s->pf==PF_BGRA?1:2);p++) {
        unsigned active=s->pf==PF_BGRA?s->w*4:s->w;
        for(unsigned i=0;i<64;i++)bad+=s->alloc[p][i]!=s->poison||s->p[p][s->size[p]+i]!=s->poison;
        for(unsigned y=0;y<(p?s->h/2:s->h);y++)for(size_t x=active;x<s->stride[p];x++)bad+=s->p[p][y*s->stride[p]+x]!=s->poison;
    }
    CHECK(!bad,"padding/guard modified pf=%08x %ux%u bad=%u",s->pf,s->w,s->h,bad);
}
static void equal(const struct surface *a,const struct surface *b,const char *label)
{
    uint64_t bad=0;
    for(unsigned p=0;p<(a->pf==PF_BGRA?1:2);p++)for(unsigned y=0;y<(p?a->h/2:a->h);y++)for(unsigned x=0;x<(a->pf==PF_BGRA?a->w*4:a->w);x++)
        bad+=a->p[p][y*a->stride[p]+x]!=b->p[p][y*b->stride[p]+x];
    CHECK(!bad,"%s active bytes=%llu differ",label,(unsigned long long)bad);
}
static unsigned clip(float x){return x<0?0:x>255?255:(unsigned)(x+0.5f);}
static void rgb_at(const struct surface *s,unsigned x,unsigned y,uint8_t out[4])
{
    if(s->pf==PF_BGRA){const uint8_t *p=s->p[0]+y*s->stride[0]+x*4;out[0]=p[2];out[1]=p[1];out[2]=p[0];out[3]=255;return;}
    float yy=s->p[0][y*s->stride[0]+x],u=s->p[1][(y/2)*s->stride[1]+(x&~1)]-128.0f,v=s->p[1][(y/2)*s->stride[1]+(x&~1)+1]-128.0f;
    if(s->pf==PF_420V){yy=(yy-16)*255/219;u*=255.0f/224;v*=255.0f/224;}
    out[0]=clip(yy+1.402f*v);out[1]=clip(yy-.344136f*u-.714136f*v);out[2]=clip(yy+1.772f*u);out[3]=255;
}
static void mirror(const struct surface *base,const struct surface *flipped,bool xflip,bool yflip)
{
    uint64_t bad=0;
    for(unsigned p=0;p<(base->pf==PF_BGRA?1:2);p++) {
        unsigned h=p?base->h/2:base->h,w=p?base->w/2:base->w,bpp=base->pf==PF_BGRA?4:p?2:1;
        for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++) {
            const uint8_t *a=base->p[p]+(yflip?h-1-y:y)*base->stride[p]+(xflip?w-1-x:x)*bpp;
            const uint8_t *b=flipped->p[p]+y*flipped->stride[p]+x*bpp;
            bad+=memcmp(a,b,bpp)!=0;
        }
    }
    CHECK(!bad,"Y+CbCr/BGRA mirror x=%d y=%d pf=%08x bad=%llu",xflip,yflip,base->pf,(unsigned long long)bad);
}
static void isp_fixtures(bool large)
{
    struct hakios_camera_frame f;uint8_t *raw=make_raw(&f,large?2048:128,large?1536:96);
    uint64_t rawhash=digest(raw,(size_t)f.stride*f.height);
    struct isp isp;isp_init(&isp);
    if(tuning_path) {
        CHECK(isp_load_tuning(&isp,tuning_path),"load existing private IMX766 tuning");
        isp_tune(&isp,335,6800);isp.wb[0]=2.1f;isp.wb[2]=1.36f;
    }
    const unsigned formats[]={PF_BGRA,PF_420F,PF_420V};
    const unsigned sizes[][2]={{64,48},{150,112},{160,122}};
    for(unsigned z=0;z<2;z++) {
        isp.zoom=z?1.14f:1.0f;
        for(unsigned shape=0;shape<(large?1:3);shape++) for(unsigned still=0;still<2;still++)for(unsigned p=0;p<3;p++) {
            unsigned w=large?(still?4032:1504):sizes[shape][0],h=large?(still?3024:1128):sizes[shape][1];
            struct surface a=surface(w,h,formats[p],0xa5),b=surface(w,h,formats[p],0x5a);
            isp.turned=false;
#ifndef ORIGINAL
            isp.mirrored=false;isp.rows_flipped=large;
#endif
            render(&a,&isp,&f,raw,still,1);render(&b,&isp,&f,raw,still,8);
            equal(&a,&b,"single vs 8 pieces + poison coverage");guards(&a);guards(&b);
            printf("PIXELS synthetic %s %ux%u pf=%08x zoom=%.2f hash=%016llx\n",still?"photo":"preview",w,h,formats[p],isp.zoom,(unsigned long long)active_hash(&a));
            for(unsigned q=0;q<4;q++) {
                uint8_t rgba[4];rgb_at(&a,w*(q&1?3:1)/4,h*(q&2?3:1)/4,rgba);
                unsigned expected=q;
#ifndef ORIGINAL
                if(large)expected^=2;
#endif
                bool correct=expected==0?rgba[0]>rgba[1]+50&&rgba[1]>rgba[2]:expected==1?rgba[1]>rgba[2]+50&&rgba[2]>rgba[0]:expected==2?rgba[2]>rgba[1]+50&&rgba[1]>rgba[0]:rgba[0]>rgba[1]+10&&rgba[1]>rgba[2]+70;
                /* The vendor CCM is intentionally not identity: it can clip
                 * green's R/B both to zero and swap red's secondary G/B.
                 * Only the primary quadrant label survives that transform;
                 * exact active-byte/UV/guard comparisons above stay strict. */
                if(tuning_path) correct=expected==0?rgba[0]>rgba[1]+50&&rgba[0]>rgba[2]+50:
                    expected==1?rgba[1]>rgba[0]+50&&rgba[1]>rgba[2]+50:
                    expected==2?rgba[2]>rgba[0]+50&&rgba[2]>rgba[1]+50:
                    rgba[0]>rgba[2]+70&&rgba[1]>rgba[2]+70;
                CHECK(correct,"quadrant%d channel order/full-vs-video qRGB=%u,%u,%u",q,rgba[0],rgba[1],rgba[2]);
            }
            if(!large) for(unsigned turns=0;turns<2;turns++)for(unsigned flips=0;flips<4;flips++) {
#ifdef ORIGINAL
                if(flips)continue;
#else
                isp.mirrored=flips&1;isp.rows_flipped=flips&2;
#endif
                isp.turned=turns;render(&b,&isp,&f,raw,still,8);
                mirror(&a,&b,(turns!=0)!=((flips&1)!=0),(turns!=0)!=((flips&2)!=0));guards(&b);
            }
            /* Independent preview/photo relation, exact YCbCr orientation and no missing rows. */
            dispose(&a);dispose(&b);
        }
    }
    CHECK(rawhash==digest(raw,(size_t)f.stride*f.height),"RAW input modified");free(raw);
}

static CVPixelBufferRef received;
static unsigned callbacks;
static struct output pool_output(const char *name,unsigned w,unsigned h,unsigned pf)
{
    CFMutableDictionaryRef attrs=(CFMutableDictionaryRef)new_dict();
    put(attrs,"Width",number_i(w));put(attrs,"Height",number_i(h));put(attrs,"PixelFormatType",number_i(pf));
    /* Use actual CoreVideo keys, not the vendor's dictionary spelling. */
    CFNumberRef n=number_i(w);CFDictionarySetValue(attrs,kCVPixelBufferWidthKey,n);CFRelease(n);
    n=number_i(h);CFDictionarySetValue(attrs,kCVPixelBufferHeightKey,n);CFRelease(n);
    n=number_i(pf);CFDictionarySetValue(attrs,kCVPixelBufferPixelFormatTypeKey,n);CFRelease(n);
    n=number_i(128);CFDictionarySetValue(attrs,kCVPixelBufferBytesPerRowAlignmentKey,n);CFRelease(n);
    n=number_i(16);CFDictionarySetValue(attrs,kCVPixelBufferExtendedPixelsBottomKey,n);CFRelease(n);
    CVPixelBufferPoolRef pool=NULL;CVReturn rc=CVPixelBufferPoolCreate(NULL,NULL,attrs,&pool);CFRelease(attrs);
    if(rc||!pool){fprintf(stderr,"pool %d\n",rc);exit(2);}
    CFMutableDictionaryRef cfg=(CFMutableDictionaryRef)new_dict();put(cfg,"BufferPool",pool);
    pixel_buffer_handler handler=^(CVPixelBufferRef pb,CMTime t){(void)t;callbacks++;received=CVPixelBufferRetain(pb);};
    return (struct output){.name=name,.config=cfg,.handler=(void *)handler};
}
static void provider_fixtures(void)
{
    struct hakios_camera_frame f;uint8_t *raw=make_raw(&f,128,96);struct isp isp;isp_init(&isp);
#ifndef ORIGINAL
    isp.rows_flipped=true;
#endif
    struct isp saved=isp;
    const unsigned formats[]={PF_420F,PF_420V,PF_BGRA};
    for(unsigned still=0;still<2;still++)for(unsigned p=0;p<3;p++) {
        struct output out=pool_output(still?"StillImage":"PrimaryScaler",160,120,formats[p]);
        callbacks=0;received=NULL;deliver(NULL,&out,&isp,&f,raw,NULL);
        CHECK(callbacks==1&&received,"actual deliver called once");
        if(received) {
            CVPixelBufferLockBaseAddress(received,kCVPixelBufferLock_ReadOnly);
            struct surface view={.w=160,.h=120,.pf=formats[p]};
            for(unsigned plane=0;plane<(formats[p]==PF_BGRA?1:2);plane++) {
                view.p[plane]=formats[p]==PF_BGRA?CVPixelBufferGetBaseAddress(received):CVPixelBufferGetBaseAddressOfPlane(received,plane);
                view.stride[plane]=formats[p]==PF_BGRA?CVPixelBufferGetBytesPerRow(received):CVPixelBufferGetBytesPerRowOfPlane(received,plane);
            }
            printf("PROVIDERPIXELS %s pf=%08x hash=%016llx\n",out.name,formats[p],(unsigned long long)active_hash(&view));
            CVPixelBufferUnlockBaseAddress(received,kCVPixelBufferLock_ReadOnly);
            CFTypeRef transfer=CVBufferCopyAttachment(received,kCVImageBufferTransferFunctionKey,NULL);
            CHECK(transfer&&CFEqual(transfer,still?kCVImageBufferTransferFunction_sRGB:kCVImageBufferTransferFunction_ITU_R_709_2),"%s transfer must match actual sRGB pixels (preview deliberately unchanged)",out.name);
            if(transfer)CFRelease(transfer);
            CFTypeRef matrix=CVBufferCopyAttachment(received,kCVImageBufferYCbCrMatrixKey,NULL);
            bool rgbphoto=still&&formats[p]==PF_BGRA;
            CHECK(rgbphoto?!matrix:matrix&&CFEqual(matrix,kCVImageBufferYCbCrMatrix_ITU_R_601_4),"%s matrix for %08x",out.name,formats[p]);
            if(matrix)CFRelease(matrix);
            CFTypeRef orientation=CVBufferCopyAttachment(received,CFSTR("Orientation"),NULL);
            CHECK(!orientation,"provider must not synthesize EXIF or rotate twice");if(orientation)CFRelease(orientation);
            if(still) {
                CFTypeRef chroma=CVBufferCopyAttachment(received,kCVImageBufferChromaLocationTopFieldKey,NULL);
                CHECK(formats[p]==PF_BGRA?!chroma:chroma&&CFEqual(chroma,kCVImageBufferChromaLocation_Center),"photo chroma siting must describe 2x2 average pf=%08x",formats[p]);
                if(chroma)CFRelease(chroma);
                size_t bottom=0;CVPixelBufferGetExtendedPixels(received,NULL,NULL,NULL,&bottom);
                CHECK(bottom==16,"fixture has actual extended bottom rows");
                CVPixelBufferLockBaseAddress(received,kCVPixelBufferLock_ReadOnly);
                unsigned bad=0;
                for(unsigned plane=0;plane<(formats[p]==PF_BGRA?1:2);plane++) {
                    size_t stride=formats[p]==PF_BGRA?CVPixelBufferGetBytesPerRow(received):CVPixelBufferGetBytesPerRowOfPlane(received,plane);
                    const uint8_t *base=formats[p]==PF_BGRA?CVPixelBufferGetBaseAddress(received):CVPixelBufferGetBaseAddressOfPlane(received,plane);
                    unsigned h=plane?60:120,rowbytes=formats[p]==PF_BGRA?160*4:160,extra=plane?(unsigned)bottom/2:(unsigned)bottom;
                    for(unsigned row=0;row<extra;row++)bad+=memcmp(base+(h+row)*stride,base+(h-1)*stride,rowbytes)!=0;
                }
                CVPixelBufferUnlockBaseAddress(received,kCVPixelBufferLock_ReadOnly);
                CHECK(!bad,"photo extended Y/UV/BGRA rows must replicate valid edge, bad rows=%u pf=%08x",bad,formats[p]);
            }
            CVPixelBufferRelease(received);received=NULL;
        }
        CHECK(!memcmp(&isp,&saved,sizeof isp),"deliver mutated preview ISP/flip state");
        let_go(&out);CFRelease(out.config);
    }
    for(int mode=0;mode<2;mode++) {
        struct output out=pool_output("StillImage",mode==0?161:160,mode==0?121:120,PF_420F);
        callbacks=0;received=NULL;
        if(mode==1)f.format=2;if(mode==2)fail_lock=1;
        deliver(NULL,&out,&isp,&f,raw,NULL);
        CHECK(callbacks==(mode==0?1:0),mode==0?"valid odd NV12 must use ceil chroma dimensions":"failed photo must NOT reach handler: invalid RAW format");
        if(received)CVPixelBufferRelease(received);received=NULL;f.format=1;CFRelease(out.config);
    }
    free(raw);
}

static void lock_failure_fixture(void)
{
    struct hakios_camera_frame f;uint8_t *raw=make_raw(&f,128,96);struct isp isp;isp_init(&isp);
    struct output out=pool_output("StillImage",160,120,PF_420F);
    callbacks=0;received=NULL;fail_lock=1;
    deliver(NULL,&out,&isp,&f,raw,NULL);
    CHECK(callbacks==0,"failed photo lock must NOT render or reach handler");
    if(received)CVPixelBufferRelease(received);CFRelease(out.config);free(raw);
}

/* ImageIO is independent of the provider. Proves the fixture detects each EXIF
 * rotation/reflection, not that Dazz uses any particular orientation value. */
static void exif_fixtures(void)
{
    struct hakios_camera_frame f;uint8_t *raw=make_raw(&f,128,96);struct isp isp;isp_init(&isp);
#ifndef ORIGINAL
    isp.rows_flipped=true; /* frozen native-confirmed preview transform */
#endif
    enum{W=160,H=120};struct surface s=surface(W,H,PF_420F,0xa5);render(&s,&isp,&f,raw,true,8);
    uint8_t *rgba=malloc(W*H*4);
    for(unsigned y=0;y<H;y++)for(unsigned x=0;x<W;x++)rgb_at(&s,x,y,rgba+(y*W+x)*4);
    CGColorSpaceRef cs=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGDataProviderRef provider=CGDataProviderCreateWithData(NULL,rgba,W*H*4,NULL);
    CGImageRef cg=CGImageCreate(W,H,8,32,W*4,cs,kCGImageAlphaNoneSkipLast|kCGBitmapByteOrder32Big,provider,NULL,false,kCGRenderingIntentDefault);
    for(int o=1;o<=8;o++) {
        CFMutableDataRef data=CFDataCreateMutable(NULL,0);
        CGImageDestinationRef dest=CGImageDestinationCreateWithData(data,CFSTR("public.jpeg"),1,NULL);
        CFMutableDictionaryRef props=(CFMutableDictionaryRef)new_dict();
        CFNumberRef n=number_i(o);CFDictionarySetValue(props,kCGImagePropertyOrientation,n);CFRelease(n);
        n=number_f(1);CFDictionarySetValue(props,kCGImageDestinationLossyCompressionQuality,n);CFRelease(n);
        CGImageDestinationAddImage(dest,cg,props);CHECK(CGImageDestinationFinalize(dest),"JPEG finalize EXIF %d",o);CFRelease(dest);CFRelease(props);
        CGImageSourceRef source=CGImageSourceCreateWithData(data,NULL);
        CFDictionaryRef got=CGImageSourceCopyPropertiesAtIndex(source,0,NULL);int actual=0;
        CFNumberGetValue(CFDictionaryGetValue(got,kCGImagePropertyOrientation),kCFNumberIntType,&actual);
        CHECK(actual==o,"JPEG EXIF retained %d",o);CFRelease(got);
        props=(CFMutableDictionaryRef)new_dict();CFDictionarySetValue(props,kCGImageSourceCreateThumbnailWithTransform,kCFBooleanTrue);
        CFDictionarySetValue(props,kCGImageSourceCreateThumbnailFromImageAlways,kCFBooleanTrue);
        n=number_i(W);CFDictionarySetValue(props,kCGImageSourceThumbnailMaxPixelSize,n);CFRelease(n);
        CGImageRef oriented=CGImageSourceCreateThumbnailAtIndex(source,0,props);CFRelease(props);
        unsigned ow=o>=5?H:W,oh=o>=5?W:H;
        CHECK(oriented&&CGImageGetWidth(oriented)==ow&&CGImageGetHeight(oriented)==oh,"EXIF %d rotated dimensions",o);
        uint8_t *decoded=calloc(ow*oh,4);
        CGContextRef ctx=CGBitmapContextCreate(decoded,ow,oh,8,ow*4,cs,kCGImageAlphaNoneSkipLast|kCGBitmapByteOrder32Big);
        CGContextDrawImage(ctx,CGRectMake(0,0,ow,oh),oriented);
        for(unsigned q=0;q<4;q++) {
            unsigned x=W*((q&1)?3:1)/4,y=H*((q&2)?3:1)/4,dx=x,dy=y;
            switch(o){case 2:dx=W-1-x;break;case 3:dx=W-1-x;dy=H-1-y;break;case 4:dy=H-1-y;break;case 5:dx=y;dy=x;break;case 6:dx=H-1-y;dy=x;break;case 7:dx=H-1-y;dy=W-1-x;break;case 8:dx=y;dy=W-1-x;break;}
            for(int c=0;c<3;c++)CHECK(abs((int)rgba[(y*W+x)*4+c]-(int)decoded[(dy*ow+dx)*4+c])<=8,"EXIF%d quadrant%u channel%d pixel map",o,q,c);
        }
        CGContextRelease(ctx);free(decoded);CGImageRelease(oriented);CFRelease(source);CFRelease(data);
    }
    CGImageRelease(cg);CGDataProviderRelease(provider);CGColorSpaceRelease(cs);free(rgba);free(raw);dispose(&s);
}
int main(int argc,char **argv)
{
    bool large=argc>1&&(!strcmp(argv[1],"--large")||!strcmp(argv[1],"--tuned-large"));
    if(argc>2&&(!strcmp(argv[1],"--tuned")||!strcmp(argv[1],"--tuned-large")))tuning_path=argv[2];
    if(argc>1&&!strcmp(argv[1],"--lock-failure")) lock_failure_fixture();
    else {
        isp_fixtures(large);
        if(!large&&!tuning_path){provider_fixtures();exif_fixtures();}
    }
    printf("RESULT tests=%u failed=%u native_tested=false synthetic_input=true real_provider=true\n",tests,failures);
    return failures?1:0;
}
