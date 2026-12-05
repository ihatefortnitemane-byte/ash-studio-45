#include "Engine.hpp"
#include <cassert>
#include <iostream>
int main(){
 ash::Track t{"Lead"};
 t.fx[0]=ash::makeInsert(ash::FX::EQ);t.fx[0].amount=17;
 t.fx[1]=ash::makeInsert(ash::FX::Compressor);t.fx[1].amount=-31;
 t.fx[2]=ash::makeInsert(ash::FX::StereoWidth);t.fx[2].amount=145;
 t.automation.push_back({2+0*5+3,{{0,1}}});
 t.automation.push_back({2+1*5+4,{{0,2}}});
 t.automation.push_back({52+0*24+7,{{0,3}}});
 t.automation.push_back({52+2*24+2,{{0,4}}});
 assert(ash::moveInsert(t,0,2));
 assert(t.fx[0].type==ash::FX::Compressor&&t.fx[0].amount==-31);
 assert(t.fx[1].type==ash::FX::StereoWidth&&t.fx[1].amount==145);
 assert(t.fx[2].type==ash::FX::EQ&&t.fx[2].amount==17);
 assert(t.automation[0].target==2+2*5+3);
 assert(t.automation[1].target==2+0*5+4);
 assert(t.automation[2].target==52+2*24+7);
 assert(t.automation[3].target==52+1*24+2);
 assert(ash::moveInsert(t,2,0));
 assert(t.fx[0].type==ash::FX::EQ&&t.fx[2].type==ash::FX::StereoWidth);
 assert(t.automation[0].target==2+0*5+3);
 assert(t.automation[2].target==52+0*24+7);
 assert(!ash::moveInsert(t,9,0));
 assert(!ash::moveInsert(t,0,0));
 std::cout<<"Insert drag-reorder, processor settings, and automation remapping passed\\n";
}
