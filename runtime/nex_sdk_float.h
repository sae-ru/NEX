#pragma once
#include "nex_value.h"
#include <cmath>

namespace nexrt {
inline Value sdkFloat(int64_t operation,double value) {
  double result;
  switch(operation) {
    case 0:result=static_cast<float>(value);break;
    case 1:result=std::sqrt(value);break;
    case 2:result=std::log(value);break;
    case 3:result=std::sin(value);break;
    case 4:result=std::cos(value);break;
    case 5:result=std::exp(value);break;
    default:return failure("E_INTERNAL","unknown floating-point operation");
  }
  if(!std::isfinite(result))return failure("E_FLOAT_RANGE","operation has no finite result");
  return success(Value::floating(result==0?0.0:result));
}
}
