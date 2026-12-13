//------------------------------------------------------------------------
// Project     : ASIO SDK
//
// Category    : Helpers
// Filename    : driver/asiosample/asiosmpl.h
// Created by  : Steinberg, 05/1996
// Description : Steinberg Audio Stream I/O Sample
//	test implementation of ASIO
//
//-----------------------------------------------------------------------------
// LICENSE
// (c) 2026, Steinberg Media Technologies GmbH, All Rights Reserved
//-----------------------------------------------------------------------------
// Redistribution and use in source and binary forms, with or without modification,
// are permitted provided that the following conditions are met:
// 
//   * Redistributions of source code must retain the above copyright notice, 
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation 
//     and/or other materials provided with the distribution.
//   * Neither the name of the Steinberg Media Technologies nor the names of its
//     contributors may be used to endorse or promote products derived from this 
//     software without specific prior written permission.
// 
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
// ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED 
// WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. 
// IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, 
// INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, 
// BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, 
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF 
// LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE 
// OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE  OF THIS SOFTWARE, EVEN IF ADVISED
// OF THE POSSIBILITY OF SUCH DAMAGE.
//-----------------------------------------------------------------------------

#pragma once

#include "common/asiosys.h"

#define TESTWAVES 1
// when true, will feed the left input (to host) with
// a sine wave, and the right one with a sawtooth

enum
{
	kBlockFrames = 256,
	kNumInputs = 16,
	kNumOutputs = 16
};

#if WINDOWS
#ifndef COM_NO_WINDOWS_H
#include <windows.h>
#endif

#include "common/combase.h"
#include "common/iasiodrv.h"

//-----------------------------------------------------------------------------
class AsioSample : public IASIO, public CUnknown
{
public:
	AsioSample (LPUNKNOWN pUnk, HRESULT* phr);
	~AsioSample ();

	DECLARE_IUNKNOWN
	//STDMETHODIMP QueryInterface(REFIID riid, void **ppv) {      \
    //    return GetOwner()->QueryInterface(riid,ppv);            \
    //};                                                          \
    //STDMETHODIMP_(ULONG) AddRef() {                             \
    //    return GetOwner()->AddRef();                            \
    //};                                                          \
    //STDMETHODIMP_(ULONG) Release() {                            \
    //    return GetOwner()->Release();                           \
    //};

	// Factory method
	static CUnknown* CreateInstance (LPUNKNOWN pUnk, HRESULT* phr);
	// IUnknown
	HRESULT STDMETHODCALLTYPE NonDelegatingQueryInterface (REFIID riid, void** ppvObject) override;
#else

#include "common/asiodrvr.h"

//-----------------------------------------------------------------------------
class AsioSample : public AsioDriver
{
public:
	AsioSample ();
	~AsioSample ();
#endif // WINDOWS

	ASIOBool init (void* sysRef) override;
	void getDriverName (char* name) override; // max kASIODriverNameLength (32 bytes incl. terminating zero)
	ASIOInt32 getDriverVersion () override;
	void getErrorMessage (char* string) override; // max kASIOErrorMessageLength (124 bytes incl. terminating zero)

	ASIOError start () override;
	ASIOError stop () override;

	ASIOError getChannels (ASIOInt32* numInputChannels, ASIOInt32* numOutputChannels) override;
	ASIOError getLatencies (ASIOInt32* inputLatency, ASIOInt32* outputLatency) override;
	ASIOError getBufferSize (ASIOInt32* minSize, ASIOInt32* maxSize, ASIOInt32* preferredSize,
	                         ASIOInt32* granularity) override;

	ASIOError canSampleRate (ASIOSampleRate sampleRate) override;
	ASIOError getSampleRate (ASIOSampleRate* sampleRate) override;
	ASIOError setSampleRate (ASIOSampleRate sampleRate) override;
	ASIOError getClockSources (ASIOClockSource* clocks, ASIOInt32* numSources) override;
	ASIOError setClockSource (ASIOInt32 index) override;

	ASIOError getSamplePosition (ASIOSamples* sPos, ASIOTimeStamp* tStamp) override;
	ASIOError getChannelInfo (ASIOChannelInfo* info) override;

	ASIOError createBuffers (ASIOBufferInfo* bufferInfos, ASIOInt32 numChannels, ASIOInt32 bufferSize,
	                         ASIOCallbacks* callbacks) override;
	ASIOError disposeBuffers () override;

	ASIOError controlPanel () override;
	ASIOError future (ASIOInt32 selector, void* opt) override;
	ASIOError outputReady () override;

	void bufferSwitch ();
	ASIOInt32 getMilliSeconds () const { return milliSeconds; }

private:

	bool inputOpen ();
#if TESTWAVES
	void makeSine (int16_t* wave) const;
	void makeSaw (int16_t* wave) const;
#endif
	void inputClose ();
	void input ();

	bool outputOpen ();
	void outputClose ();
	void output ();

	void timerOn ();
	void timerOff ();
	void bufferSwitchX ();

	double samplePosition;
	double sampleRate;
	ASIOCallbacks* callbacks {nullptr};
	ASIOTime asioTime;
	ASIOTimeStamp theSystemTime;
	int16_t* inputBuffers[kNumInputs * 2] {nullptr};
	int16_t* outputBuffers[kNumOutputs * 2] {nullptr};
#if TESTWAVES
	int16_t* sineWave {nullptr};
	int16_t* sawTooth {nullptr};
#endif
	ASIOInt32 inMap[kNumInputs];
	ASIOInt32 outMap[kNumOutputs];
	ASIOInt32 blockFrames;
	ASIOInt32 inputLatency;
	ASIOInt32 outputLatency;
	ASIOInt32 activeInputs;
	ASIOInt32 activeOutputs;
	ASIOInt32 toggle;
	ASIOInt32 milliSeconds;
	bool active, started;
	bool timeInfoMode, tcRead;
	char errorMessage[kASIOErrorMessageLength];
	void* sysRef {nullptr};
};
