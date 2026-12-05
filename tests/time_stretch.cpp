#include "TimeStretch.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>
int main(){
 constexpr double sr=44100.0;std::vector<double> l(44100),r(44100);
 for(size_t i=0;i<l.size();++i){l[i]=.7*std::sin(2*3.141592653589793*440.0*i/sr);r[i]=.4*std::sin(2*3.141592653589793*660.0*i/sr);}
 for(size_t target:{22050u,88200u}){
  std::vector<double> a,b;assert(ash::wsolaStretch(l,r,target,sr,a,b));assert(a.size()==target&&b.size()==target);
  double energy=0;size_t crossings=0;for(size_t i=1;i<a.size();++i){assert(std::isfinite(a[i])&&std::isfinite(b[i]));energy+=a[i]*a[i];if(a[i-1]<=0&&a[i]>0)++crossings;}
  assert(energy>double(target)*.05);double tailEnergy=0;for(size_t i=target*95/100;i<target;++i)tailEnergy+=a[i]*a[i];assert(tailEnergy>double(target)*.001);double hz=double(crossings)*sr/double(target);assert(hz>400&&hz<480);
 }
 std::vector<double> copyL,copyR;assert(ash::wsolaStretch(l,r,l.size(),sr,copyL,copyR));assert(copyL==l&&copyR==r);
 std::cout<<"Native WSOLA time-stretch tests passed\n";
}
