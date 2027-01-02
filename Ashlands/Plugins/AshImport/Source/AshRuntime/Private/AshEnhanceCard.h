// A model on the graphics card beside the game's own work. The engine's way of running one (NNE) puts it into the queue the game is drawn with, where a
// piece of 35 ms is a frame of 40; here it has a queue of its own, and the card does both at once. Windows only; elsewhere the engine's way is used.
// Written from ONNX Runtime's and DirectML's public headers (both MIT, they come with the engine).
#pragma once

#include "CoreMinimal.h"

class FAshCardModel
{
public:
	virtual ~FAshCardModel() = default;
	virtual bool Run(const float* In, float* Out) = 0;  // all of the one input to all of the one output
	// Inputs and outputs are 1 x 3 x side x side. Null, and why, if this computer cannot. Any thread.
	static TSharedPtr<FAshCardModel> Open(TConstArrayView64<uint8> Onnx, int32 InSide, int32 OutSide, FString& Why);
};
