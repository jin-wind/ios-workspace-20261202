/* Actual provider render_piece/deliver + actual ISP, synthetic RAW only.
 * CPU memory inspection; no CoreImage, Metal, app execution, or device open. */
#include "camera_device.c"
#include <assert.h>

static const unsigned colours[4][3] = {{650,120,80},{90,570,150},{100,190,730},{580,470,90}};
static uint64_t hash_bytes(const void *p, size_t n)
{
	const uint8_t *s=p; uint64_t h=14695981039346656037ull;
	for (size_t i=0;i<n;i++) h=(h^s[i])*1099511628211ull;
	return h;
}
static uint8_t *raw_scene(struct hakios_camera_frame *f, unsigned w, unsigned h)
{
	*f=(struct hakios_camera_frame){.width=w,.height=h,.stride=w/4*5+32,.format=1,.bayer=3,.black=64,.sensor=1,.sequence=7};
	uint8_t *raw=malloc((size_t)f->stride*h); assert(raw); memset(raw,0xa7,(size_t)f->stride*h);
	for(unsigned y=0;y<h;y++) for(unsigned x=0;x<w;x+=4) {
		unsigned v[4];
		for(unsigned k=0;k<4;k++) {
			unsigned xx=x+k,q=(y>=h/2)*2+(xx>=w/2),c=(y&1)?((xx&1)?0:1):((xx&1)?1:2);
			/* Four unequal colour corners plus an off-centre dark L. */
			bool mark=(xx>=w*7/16 && xx<w*8/16 && y>=h*5/16 && y<h*10/16) ||
			    (xx>=w*7/16 && xx<w*11/16 && y>=h*9/16 && y<h*10/16);
			v[k]=64+(mark?25:colours[q][c]);
		}
		uint8_t *p=raw+(size_t)y*f->stride+x/4*5;
		for(unsigned k=0;k<4;k++)p[k]=v[k]>>2;
		p[4]=(v[0]&3)|((v[1]&3)<<2)|((v[2]&3)<<4)|((v[3]&3)<<6);
	}
	return raw;
}

static CVPixelBufferRef picture(const struct isp *isp,const struct hakios_camera_frame *f,const uint8_t *raw,
    unsigned w,unsigned h,unsigned pf,bool still,unsigned pieces)
{
	CVPixelBufferRef pb=NULL;
	assert(CVPixelBufferCreate(NULL,w,h,pf,NULL,&pb)==0 && pb);
	assert(CVPixelBufferLockBaseAddress(pb,0)==0);
	struct render_job job={isp,f,raw,pb,pf,w,h,pieces,still&&pf!=PF_BGRA};
	dispatch_apply_f(pieces,dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE,0),&job,render_piece);
	assert(CVPixelBufferUnlockBaseAddress(pb,0)==0);return pb;
}
static void rgb_at(CVPixelBufferRef pb,unsigned x,unsigned y,double v[3])
{
	if(CVPixelBufferGetPixelFormatType(pb)==PF_BGRA) {
		uint8_t *p=(uint8_t *)CVPixelBufferGetBaseAddress(pb)+y*CVPixelBufferGetBytesPerRow(pb)+4*x;
		v[0]=p[2];v[1]=p[1];v[2]=p[0];return;
	}
	uint8_t *a=CVPixelBufferGetBaseAddressOfPlane(pb,0),*b=CVPixelBufferGetBaseAddressOfPlane(pb,1);
	double yy=a[y*CVPixelBufferGetBytesPerRowOfPlane(pb,0)+x];
	size_t i=(y/2)*CVPixelBufferGetBytesPerRowOfPlane(pb,1)+(x&~1u);
	double u=b[i]-128.,vv=b[i+1]-128.;
	if(CVPixelBufferGetPixelFormatType(pb)==PF_420V) {yy=(yy-16)*255/219;u*=255./224;vv*=255./224;}
	v[0]=yy+1.402*vv;v[1]=yy-.344136*u-.714136*vv;v[2]=yy+1.772*u;
}
static uint64_t inspect(CVPixelBufferRef pb, bool xf,bool yf,char labels[5])
{
	assert(CVPixelBufferLockBaseAddress(pb,kCVPixelBufferLock_ReadOnly)==0);
	unsigned w=(unsigned)CVPixelBufferGetWidth(pb),h=(unsigned)CVPixelBufferGetHeight(pb);
	for(unsigned q=0;q<4;q++) {
		double v[3];rgb_at(pb,w*(q&1?3:1)/4,h*(q&2?3:1)/4,v);
		unsigned label=(v[0]>v[2]+70 && v[1]>v[2]+70)?3:v[0]>v[1]&&v[0]>v[2]?0:v[1]>v[2]?1:2;
		labels[q]='A'+label;
		assert(label==(q^(xf?1:0)^(yf?2:0)));
	}
	labels[4]=0;uint64_t hash=0;
	bool bgra=CVPixelBufferGetPixelFormatType(pb)==PF_BGRA;
	for(unsigned p=0;p<(bgra?1:2);p++) {
		uint8_t *base=bgra?CVPixelBufferGetBaseAddress(pb):CVPixelBufferGetBaseAddressOfPlane(pb,p);
		size_t stride=bgra?CVPixelBufferGetBytesPerRow(pb):CVPixelBufferGetBytesPerRowOfPlane(pb,p);
		for(unsigned y=0;y<(p?h/2:h);y++)hash=(hash*1099511628211ull)^hash_bytes(base+y*stride,bgra?w*4:w);
	}
	assert(CVPixelBufferUnlockBaseAddress(pb,kCVPixelBufferLock_ReadOnly)==0);return hash;
}

static void geometry(bool large)
{
	struct hakios_camera_frame f;uint8_t *raw=raw_scene(&f,large?2048:128,large?1536:96);
	uint64_t original=hash_bytes(raw,(size_t)f.stride*f.height);
	struct isp isp;isp_init(&isp);unsigned cases=0;
	unsigned formats[]={PF_BGRA,PF_420F,PF_420V,PF_420F};
	for(unsigned mode=0;mode<(large?1:2);mode++)for(unsigned turn=0;turn<(large?1:2);turn++)
	for(unsigned flips=0;flips<(large?1:4);flips++) {
#ifdef ORIGINAL
		if(flips)continue;
#else
		isp.mirrored=flips&1;isp.rows_flipped=large?true:!!(flips&2);
#endif
		isp.turned=turn;isp.zoom=1;
		bool xf=!!turn,yf=!!turn;
#ifndef ORIGINAL
		xf^=isp.mirrored;yf^=isp.rows_flipped;
#endif
		for(unsigned path=0;path<4;path++) {
			unsigned w=large?(path==3?4032:1504):(mode?160:64),h=large?(path==3?3024:1128):(mode?120:48);
			char a[5],b[5];CVPixelBufferRef one=picture(&isp,&f,raw,w,h,formats[path],path==3,1);
			CVPixelBufferRef eight=picture(&isp,&f,raw,w,h,formats[path],path==3,8);
			uint64_t h1=inspect(one,xf,yf,a),h8=inspect(eight,xf,yf,b);assert(h1==h8);
			printf("GEOMETRY path=%u size=%ux%u turn=%u flips=%u labels=%s hash=%016llx pieces=1/8-equal\n",
			    path,w,h,turn,large?2:flips,a,(unsigned long long)h1);
			CVPixelBufferRelease(one);CVPixelBufferRelease(eight);cases++;
		}
	}
	assert(hash_bytes(raw,(size_t)f.stride*f.height)==original);free(raw);
	printf("RESULT geometry cases=%u PASS CPU-only, labels TL/TR/BL/BR\n",cases);
}

/* Reuse ONE output object, as happens when the graph is rebuilt. The original
 * first-picture log cannot show these changes. No device worker is started. */
static void transitions(void)
{
	struct hakios_camera_frame f;uint8_t *raw=raw_scene(&f,128,96);struct isp isp;isp_init(&isp);
	struct output out={.name="PrimaryScaler"};struct stream s={.camera=&cameras[0],.port=CFSTR("BackFacingCamera")};
	unsigned formats[]={PF_BGRA,PF_BGRA,PF_420F,PF_420F,PF_420F,PF_420F,PF_BGRA};
	for(unsigned i=0;i<7;i++) {
		unsigned w=i==3||i==4?176:160,h=120,pf=formats[i];CFMutableDictionaryRef attrs=(CFMutableDictionaryRef)new_dict();
		CFNumberRef n=number_i(w);CFDictionarySetValue(attrs,kCVPixelBufferWidthKey,n);CFRelease(n);
		n=number_i(h);CFDictionarySetValue(attrs,kCVPixelBufferHeightKey,n);CFRelease(n);
		n=number_i(pf);CFDictionarySetValue(attrs,kCVPixelBufferPixelFormatTypeKey,n);CFRelease(n);
		CVPixelBufferPoolRef pool=NULL;assert(CVPixelBufferPoolCreate(NULL,NULL,attrs,&pool)==0);CFRelease(attrs);
		CFMutableDictionaryRef cfg=(CFMutableDictionaryRef)new_dict();put(cfg,"BufferPool",pool);
		if(i>=4)put(cfg,"Rotation",number_i(90));
		out.config=cfg;
		__block unsigned calls=0;
		pixel_buffer_handler handler=^(CVPixelBufferRef pb,CMTime time){
			(void)time;char label[5];uint64_t hash=inspect(pb,false,false,label);calls++;
			printf("DELIVERY i=%u pf=%08x labels=%s hash=%016llx\n",i,pf,label,(unsigned long long)hash);
		};
		out.handler=(void*)handler;deliver(&s,&out,&isp,&f,raw,NULL);assert(calls==1);
		let_go(&out);CFRelease(cfg);out.config=NULL;
	}
	free(raw);printf("RESULT transitions PASS; 7 callbacks (observer change count checked by runner)\n");
}
#ifdef ORIENTATION_OBSERVE_TEST
static void *test_storage(CMBaseObjectRef o) { return (void *)o; }
static void request_fixtures(void)
{
	struct stream s={.camera=&cameras[0]};pthread_mutex_init(&s.lock,NULL);derived_storage=test_storage;
	int values[]={0,0,1,1,3};
	/* Observation must not re-lock the graph's lock or change its get/set behavior. */
	pthread_mutex_lock(&s.lock);
	for(unsigned i=0;i<5;i++) {
		CFNumberRef n=number_i(values[i]);assert(stream_set_property((CMBaseObjectRef)&s,CFSTR("DeviceOrientation"),n)==0);
		CFRelease(n);
	}
	pthread_mutex_unlock(&s.lock);
	CFNumberRef got=NULL;int n=-1;
	assert(stream_copy_property((CMBaseObjectRef)&s,CFSTR("DeviceOrientation"),NULL,&got)==0);
	CFNumberGetValue(got,kCFNumberIntType,&n);CFRelease(got);assert(n==0);
	assert(s.orientation_request_seen && s.orientation_request==3);pthread_mutex_destroy(&s.lock);
	puts("RESULT requests PASS; 5 sets, get remains 0, no stream-lock reentry");
}
#endif
int main(int argc,char **argv)
{
#ifdef ORIENTATION_OBSERVE_TEST
	if(argc==2 && !strcmp(argv[1],"--requests")){request_fixtures();return 0;}
#endif
	if(argc==2 && !strcmp(argv[1],"--transitions"))transitions();else geometry(argc==2 && !strcmp(argv[1],"--large"));
	return 0;
}
