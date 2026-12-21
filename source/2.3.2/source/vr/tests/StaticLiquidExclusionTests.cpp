#include "PCH.h"
#include "StaticLiquidExclusion.h"
#include <iostream>
using namespace nuka;
int main(){
 auto check=[](bool ok){if(!ok)throw std::runtime_error("static liquid exclusion scope regression");};
 check(IsOppressorStaticLiquid("Inside_Liquid_Low:0",1763,8868));
 check(IsOppressorStaticLiquid("Inside_Liquid_Top_Low:0",50,102));
 check(!IsOppressorStaticLiquid("Inside_Liquid_Low:0",1763,8865));
 check(!IsOppressorStaticLiquid("Inside_Liquid_Top_Low:0",51,102));
 for(auto name:{"Nuka_Bottle_Detail_Low:0","DynamicBottleLiquids:op_nukacola","BottleCap_Low_New_UV:0","fin","Liquid_Low001:0"})
     check(!IsOppressorLiquidName(name)&&!IsOppressorStaticLiquid(name,1763,8868));
 check(IsOppressorLiquidOwner("DynamicBottleLiquids:op_nukacola",2932,15132,"Inside_Liquid_Low:0",1763,8868));
 check(!IsOppressorLiquidOwner("Nuka_Bottle_Low:0",2932,15132,"Inside_Liquid_Low:0",1763,8868));
 check(!IsOppressorLiquidOwner("DynamicBottleLiquids:op_nukacola",2931,15132,"Inside_Liquid_Low:0",1763,8868));
 check(!IsOppressorLiquidOwner("DynamicBottleLiquids:op_nukacola",2932,15132,"",0,0));
 check(!IsOppressorLiquidOwner("DynamicBottleLiquids:op_nukacola",2932,15132,"Other_Liquid",1763,8868));
 std::cout<<"PASS: static body/top identities and owner profile; unrelated geometry and missing/mismatched selectors preserved.\n";
}
