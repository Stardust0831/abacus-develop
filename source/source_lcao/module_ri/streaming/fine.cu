// Build the CUDA kernel independently and set RIRS_LIB to the resulting library path.
// nvcc -arch=sm_70 -O3 -shared -Xcompiler -fPIC fine.cu -lcublas -o fine.so
#include <cuda_runtime.h>
#include <cublas_v2.h>
#include <cmath>
#include <stdexcept>
#include "matrix_extent.h"
#include "fourier_blocks.cuh"
#include "potential_data.h"
#include <memory>
#include <algorithm>
#include <thrust/device_vector.h>

#include "sampling_grid.h"

// The last z slice may contain inactive columns.
__device__ inline unsigned int sample_column()
{
    return blockIdx.y + blockIdx.z * gridDim.y;
}

__global__ void sample_grid(const double* points,int s,const double* images,
                            const double* tables,double* phi,double* psi,const double* mapping,int count,
                            const double* phases,size_t panel)
{
    int k=blockIdx.x*blockDim.x+threadIdx.x;
    const unsigned int column=sample_column();
    if(k>=s || column>=count) return;
    const double* image=images+size_t(column)*7;
    const double* q=points+size_t(4)*k;
    double x=q[0]-image[0],y=q[1]-image[1],z=q[2]-image[2];
    double r=sqrt(x*x+y*y+z*z);
    if(r>=image[6]) return;
    double u=r<1e-9?0:z/r;
    double angle=fabs(x)>1e-9?atan(y/x)+(x<0?M_PI:0):copysign(M_PI/2,y);
    double yl[121],diag=1;
    int top=int(image[5]);
    for(int m=0;m<=top;++m)
    {
        double a=0,b=diag,ratio=1;
        for(int j=1;j<=2*m;++j) ratio/=j;
        double sn,cs;
        sincos(m*angle,&sn,&cs);
        for(int l=m;l<=top;++l)
        {
            int lm=l*l+(m?2*m-1:0);
            double c=b*sqrt((2*l+1)*(m?2.:1.)*ratio/(4*M_PI));
            yl[lm]=c*cs;
            if(m) yl[lm+1]=c*sn;
            double next=((2*l+1)*u*b-(l+m)*a)/(l+1-m);
            a=b; b=next;
            ratio*=double(l+1-m)/(l+1+m);
        }
        diag*=-(2*m+1)*sqrt(fmax(0.,1-u*u));
    }
    const double* tab=tables+size_t(image[3]);
    for(int i=0;i<int(image[4]);++i,tab+=5)
    {
        if(r>=tab[0] || (tab[4]<0 ? !psi : !phi)) continue;
        double h=tab[1];
        int j=int(r/h),l=int(tab[2]);
        double t=r/h-j;
        const double* p=tables+size_t(tab[3])+size_t(2)*j;
        double f=(1-t)*(1-t)*((1+2*t)*p[0]+h*t*p[1])+t*t*((3-2*t)*p[2]+h*(t-1)*p[3]);
        int offset=int(tab[4]);
        if(mapping && offset>=0)
        {
            offset=int(mapping[offset]);
            if(offset<0) continue;
        }
        double* out=offset<0?psi+size_t(-offset-1)*s:phi+size_t(offset)*s;
        for(int m=0;m<=2*l;++m)
        {
            const double value=f*yl[l*l+m];
            double* dst=out+k+size_t(m)*s;
            atomicAdd(dst,phases ? phases[2*column]*value : value);
            if(panel) atomicAdd(dst+panel,phases[2*column+1]*value);
        }
    }
}
__global__ void square(double* o,const double* q,int n)
{
    int i=blockDim.x*blockIdx.x+threadIdx.x;
    if(i<n) {const size_t j=i+size_t(blockIdx.y)*n;o[j]*=o[j]*q[4*blockIdx.y+3];}
}
__global__ void response(double* o,const double* a,const double* q,int n)
{
    int i=blockDim.x*blockIdx.x+threadIdx.x;
    if(i<n) {const size_t j=i+size_t(blockIdx.y)*n;o[j]*=a[j]*q[4*blockIdx.y+3];}
}
template<bool scatter>
__global__ void active_columns(double* packed,double* dense,const double* mapping,int n,int columns)
{
    int i=blockIdx.x*blockDim.x+threadIdx.x;
    const unsigned int j=sample_column();
    if(i>=n || j>=columns) return;
    const int k=int(mapping[j]);
    if(k<0)
    {
        if(!scatter) packed[i+size_t(n)*j]=0;
        return;
    }
    if(scatter) dense[i+size_t(n)*k]+=packed[i+size_t(n)*j];
    else packed[i+size_t(n)*j]=dense[i+size_t(n)*k];
}
namespace rirs
{
struct DeviceTile
{
    thrust::device_vector<double> storage;
    double* ptr=nullptr;

    void reserve(size_t count)
    {
        if(storage.size()<count)
        {
            storage.resize(count);
            ptr=thrust::raw_pointer_cast(storage.data());
        }
    }
    void upload(const std::vector<double>& values)
    {
        reserve(values.size());
        if(!values.empty() && cudaMemcpy(ptr,values.data(),values.size()*sizeof(double),
                                         cudaMemcpyHostToDevice)!=cudaSuccess)
            throw std::runtime_error("periodic sampling upload");
    }
    void clear(size_t count)
    {
        reserve(count);
        sampling_clear(ptr,count);
    }
};
}

#include "ionic.cuh"
#include "potential.cuh"
inline void sample_batch(int s,int m,int p,int count,double* points,double* images,double* tables,
                         double* phi,double* psi,double* mapping)
{
    sampling_clear(phi,size_t(s)*m);
    sampling_clear(psi,size_t(s)*p);
    if (!count) return;
    sample_grid<<<sampling_grid((size_t(s)+127)/128,count),128>>>(points,s,images,tables,phi,psi,mapping,count,nullptr,0);
    sampling_check("RI-RS basis samples");
}
extern "C" void split_grid_v3(cublasHandle_t h,const rirs::PotentialData& field,int s,int p,int count,
                           double* points,double* images,double* tables,double* phi,double* psi,double* mapping,
                           int m,int owner,const double* center,std::vector<double>* forces,int nat,
                           std::shared_ptr<rirs::Potential>& projection)
{
    if (!s) return;
    if (count<0) throw std::invalid_argument("RI-RS negative image count");
    if (!forces) sample_batch(s,m,p,count,points,images,tables,phi,psi,mapping);
    const double3 origin=make_double3(center[0],center[1],center[2]);
    if (!projection) projection=std::make_shared<rirs::Potential>();
    projection->project(h,field,s,points,p,psi,owner,origin,forces,nat);
}
extern "C" void fine_batch_v2(cublasHandle_t handle,int n,int m,int p,int s,int count,
    double* points,double* images,double* tables,double* phi,double* psi,double* x,double* o,double* rhs,
    double* mapping,int active,double* packed,bool reverse,bool ionic)
{
    if (!s || !n) return;
    if (count==INT_MIN) throw std::invalid_argument("RI-RS invalid cached image count");
    if(count>0) sample_batch(s,m,p,count,points,images,tables,phi,psi,mapping);
    else count=-count; // The caller has already sampled this batch.
    double* xd=x;
    double* v=reverse?x+size_t(n)*m:nullptr;
    if(mapping)
    {
        active_columns<false><<<sampling_grid((size_t(n)+255)/256,active),256>>>(packed,x,mapping+m,n,active);
        xd=packed;
    }
    const double one=1,zero=0;
    if(cudaGetLastError()!=cudaSuccess ||
       cublasDgemm(handle,CUBLAS_OP_N,CUBLAS_OP_T,n,s,active,&one,xd,n,phi,s,&zero,o,n))
        throw std::runtime_error("fine AO sampling");
    if(reverse)
    {
        if(cublasDgemm(handle,CUBLAS_OP_N,CUBLAS_OP_T,n,s,p,&one,v,n,psi,s,&zero,o+size_t(n)*s,n))
            throw std::runtime_error("RHS response");
        if(ionic)
        {
            sampling_clear(rhs,s+size_t(3)*count);
            ionic_pairs<<<dim3((size_t(n)+255)/256,s),256>>>(o,o+size_t(n)*s,points,n,rhs);
            sampling_check("RI-RS ionic pairs");
            if(cublasDgemm(handle,CUBLAS_OP_T,CUBLAS_OP_N,s,active,n,&one,o,n,xd,n,&zero,phi,s) ||
               cublasDgemm(handle,CUBLAS_OP_T,CUBLAS_OP_N,s,p,n,&one,o+size_t(n)*s,n,v,n,&zero,psi,s))
                throw std::runtime_error("sample adjoint");
            if (count) ionic_sample<false,false><<<sampling_grid((size_t(s)+127)/128,count),128>>>(points,s,images,tables,phi,psi,rhs+s,mapping,1,s,count);
            sampling_check("RI-RS ionic samples");
            return;
        }
        response<<<dim3((size_t(n)+255)/256,s),256>>>(o,o+size_t(n)*s,points,n);
        sampling_check("RI-RS response");
        if(cublasDgemm(handle,CUBLAS_OP_N,CUBLAS_OP_N,n,active,s,&one,o,n,phi,s,
                       mapping?&zero:&one,mapping?packed:rhs,n))
            throw std::runtime_error("AO response");
        if(mapping) active_columns<true><<<sampling_grid((size_t(n)+255)/256,active),256>>>(packed,rhs,mapping+m,n,active);
        sampling_check("RI-RS active columns");
        return;
    }
    square<<<dim3((size_t(n)+255)/256,s),256>>>(o,points,n);
    if(cudaGetLastError()!=cudaSuccess ||
       cublasDgemm(handle,CUBLAS_OP_N,CUBLAS_OP_N,n,p,s,&one,o,n,psi,s,&one,rhs,n))
        throw std::runtime_error("fine RHS contraction");
}
#include "transfer_batch.cuh"
#include "bloch_sparse.cuh"
#include "linear_quad.cuh"
