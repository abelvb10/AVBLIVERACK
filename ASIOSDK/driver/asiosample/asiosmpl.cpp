//------------------------------------------------------------------------
// Project     : ASIO SDK
//
// Category    : Helpers
// Filename    : driver/asiosample/asiosmpl.cpp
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
/*
	sample implementation of ASIO. can be set to simulate input with some
	stupid oscillators.
	this driver doesn't output sound at all...
	timing is done via the extended time manager on the mac, and
	a simple thread on pc.
	you may test various configurations by changing the kNumInputs/Outputs,
	and kBlockFrames. note that when using wave generation, as i/o is not optimized
	at all, it moves quite a bit of memory, too many i/o channels may make it
	pretty slow.

	if you use this file as a template, make sure to resolve places where the
	search string !!! can be found...
*/

#include <cstdio>
#include <cstring>
#include "asiosmpl.h"

#if TESTWAVES
#include <cmath>
#endif

//-----------------------------------------------------------------------------

// extern
void getNanoSeconds (ASIOTimeStamp* time);

// local

double AsioSamples2double (ASIOSamples* samples);

static const double twoRaisedTo32 = 4294967296.;
static const double twoRaisedTo32Reciprocal = 1. / twoRaisedTo32;

//----------------------------------------------------------------------------
// on windows, we do the COM stuff.

#if WINDOWS
#include "windows.h"

// class id. !!! NOTE: !!! you will obviously have to create your own class id!
// {188135E1-D565-11d2-854F-00A0C99F5D19}
CLSID IID_ASIO_DRIVER = {
    0x188135e1, 0xd565, 0x11d2, {0x85, 0x4f, 0x0, 0xa0, 0xc9, 0x9f, 0x5d, 0x19}};

CFactoryTemplate g_Templates[1] = {{L"ASIOSAMPLE", &IID_ASIO_DRIVER, AsioSample::CreateInstance}};
int g_cTemplates = sizeof (g_Templates) / sizeof (g_Templates[0]);

//-----------------------------------------------------------------------------
CUnknown* AsioSample::CreateInstance (LPUNKNOWN pUnk, HRESULT* phr)
{
	return (CUnknown*)new AsioSample (pUnk, phr);
}

//-----------------------------------------------------------------------------
STDMETHODIMP AsioSample::NonDelegatingQueryInterface (REFIID riid, void** ppv)
{
	if (riid == IID_ASIO_DRIVER)
	{
		return GetInterface (this, ppv);
	}
	return CUnknown::NonDelegatingQueryInterface (riid, ppv);
}

// ++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	Register ASIO Driver
// ++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
extern LONG RegisterAsioDriver (CLSID, char*, char*, char*, char*);
extern LONG UnregisterAsioDriver (CLSID, char*, char*);

//-----------------------------------------------------------------------------
// Server registration, called on REGSVR32.EXE "the dllname.dll"
HRESULT _stdcall DllRegisterServer ()
{
	LONG rc = RegisterAsioDriver (IID_ASIO_DRIVER, "ASIOSample.dll", "ASIO Sample Driver",
	                              "ASIO Sample", "Apartment");
	if (rc)
	{
		char errstr[128] = {0};
		snprintf (errstr, sizeof (errstr), "Register Server failed ! (%d)", rc);
		MessageBox (nullptr, (LPCTSTR)errstr, (LPCTSTR) "ASIO sample Driver", MB_OK);
		return -1;
	}

	return S_OK;
}

//-----------------------------------------------------------------------------
// Server unregistration
HRESULT _stdcall DllUnregisterServer ()
{
	LONG rc = UnregisterAsioDriver (IID_ASIO_DRIVER, "ASIOSample.dll", "ASIO Sample Driver");
	if (rc)
	{
		char errstr[128] = {0};
		snprintf (errstr, sizeof (errstr), "Unregister Server failed ! (%d)", rc);
		MessageBox (nullptr, (LPCTSTR)errstr, (LPCTSTR) "ASIO Sample Driver", MB_OK);
		return -1;
	}

	return S_OK;
}
#endif // WINDOWS

//-----------------------------------------------------------------------------
#if WINDOWS
AsioSample::AsioSample (LPUNKNOWN pUnk, HRESULT* phr)
: CUnknown ("ASIOSAMPLE", pUnk, phr)
#else
AsioSample::AsioSample ()
: AsioDriver ()
#endif // WINDOWS
{
	blockFrames = kBlockFrames;
	inputLatency = blockFrames; // typically
	outputLatency = blockFrames * 2;
	// typically blockFrames * 2; try to get 1 by offering direct buffer
	// access, and using asioPostOutput for lower latency
	samplePosition = 0;
	sampleRate = 44100.;
	milliSeconds = static_cast<ASIOInt32> ((double)(kBlockFrames * 1000) / sampleRate);
	active = false;
	started = false;
	timeInfoMode = false;
	tcRead = false;
	for (int32_t i = 0; i < kNumInputs; i++)
	{
		inputBuffers[i] = nullptr;
		inMap[i] = 0;
	}
#if TESTWAVES
	sawTooth = sineWave = nullptr;
#endif
	for (int32_t i = 0; i < kNumOutputs; i++)
	{
		outputBuffers[i] = nullptr;
		outMap[i] = 0;
	}
	callbacks = nullptr;
	activeInputs = activeOutputs = 0;
	toggle = 0;
}

//-----------------------------------------------------------------------------
AsioSample::~AsioSample ()
{
	stop ();
	outputClose ();
	inputClose ();
	disposeBuffers ();
}

//-----------------------------------------------------------------------------
void AsioSample::getDriverName (char* name)
{
	if (name)
		strcpy (name, "Sample ASIO");
}

//-----------------------------------------------------------------------------
ASIOInt32 AsioSample::getDriverVersion ()
{
	return 0x00000001L;
}

//-----------------------------------------------------------------------------
void AsioSample::getErrorMessage (char* string)
{
	if (string)
		strcpy (string, errorMessage);
}

//-----------------------------------------------------------------------------
ASIOBool AsioSample::init (void* _sysRef)
{
	sysRef = _sysRef;
	if (active)
		return true;

	strcpy (errorMessage, "ASIO Driver open Failure!");
	if (inputOpen ())
	{
		if (outputOpen ())
		{
			active = true;
			return true;
		}
	}
	timerOff (); // de-activate 'hardware'

	outputClose ();
	inputClose ();
	return false;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::start ()
{
	if (!callbacks)
		return ASE_NotPresent;

	started = false;
	samplePosition = 0;
	theSystemTime.lo = theSystemTime.hi = 0;
	toggle = 0;

	timerOn (); // activate 'hardware'
	started = true;

	return ASE_OK;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::stop ()
{
	started = false;
	timerOff (); // de-activate 'hardware'
	return ASE_OK;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::getChannels (ASIOInt32* numInputChannels, ASIOInt32* numOutputChannels)
{
	*numInputChannels = kNumInputs;
	*numOutputChannels = kNumOutputs;
	return ASE_OK;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::getLatencies (ASIOInt32* _inputLatency, ASIOInt32* _outputLatency)
{
	*_inputLatency = inputLatency;
	*_outputLatency = outputLatency;
	return ASE_OK;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::getBufferSize (ASIOInt32* minSize, ASIOInt32* maxSize, ASIOInt32* preferredSize,
                                     ASIOInt32* granularity)
{
	*minSize = *maxSize = *preferredSize = blockFrames; // allow this size only
	*granularity = 0;
	return ASE_OK;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::canSampleRate (ASIOSampleRate _sampleRate)
{
	// allow these rates only
	if (_sampleRate == 44100. || _sampleRate == 48000.)
		return ASE_OK;
	return ASE_NoClock;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::getSampleRate (ASIOSampleRate* _sampleRate)
{
	if (_sampleRate)
		*_sampleRate = sampleRate;
	return ASE_OK;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::setSampleRate (ASIOSampleRate _sampleRate)
{
	if (_sampleRate != 44100. && _sampleRate != 48000.)
		return ASE_NoClock;
	if (_sampleRate != sampleRate)
	{
		sampleRate = _sampleRate;
		asioTime.timeInfo.sampleRate = sampleRate;
		asioTime.timeInfo.flags |= kSampleRateChanged;
		milliSeconds = static_cast<ASIOInt32> ((double)(kBlockFrames * 1000) / sampleRate);
		if (callbacks && callbacks->sampleRateDidChange)
			callbacks->sampleRateDidChange (sampleRate);
	}
	return ASE_OK;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::getClockSources (ASIOClockSource* clocks, ASIOInt32* numSources)
{
	if (!clocks || !numSources)
		return ASE_InvalidParameter;

	// internal
	clocks->index = 0;
	clocks->associatedChannel = -1;
	clocks->associatedGroup = -1;
	clocks->isCurrentSource = ASIOTrue;
	strcpy (clocks->name, "Internal");
	*numSources = 1;

	return ASE_OK;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::setClockSource (ASIOInt32 index)
{
	if (!index)
	{
		asioTime.timeInfo.flags |= kClockSourceChanged;
		return ASE_OK;
	}
	return ASE_NotPresent;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::getSamplePosition (ASIOSamples* sPos, ASIOTimeStamp* tStamp)
{
	if (!sPos && !tStamp)
		return ASE_InvalidParameter;

	if (tStamp)
	{
		tStamp->lo = theSystemTime.lo;
		tStamp->hi = theSystemTime.hi;
	}
	if (sPos)
	{
		if (samplePosition >= twoRaisedTo32)
		{
			sPos->hi = static_cast<ASIOInt32> (samplePosition * twoRaisedTo32Reciprocal);
			sPos->lo = static_cast<ASIOInt32> (samplePosition - (sPos->hi * twoRaisedTo32));
		}
		else
		{
			sPos->hi = 0;
			sPos->lo = static_cast<ASIOInt32> (samplePosition);
		}
	}
	return ASE_OK;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::getChannelInfo (ASIOChannelInfo* info)
{
	if (!info || info->channel < 0 ||
	    (info->isInput ? info->channel >= kNumInputs : info->channel >= kNumOutputs))
		return ASE_InvalidParameter;
#if WINDOWS
	info->type = ASIOSTInt16LSB;
#else
	info->type = ASIOSTInt16MSB;
#endif
	info->channelGroup = 0;
	info->isActive = ASIOFalse;

	if (info->isInput)
	{
		for (ASIOInt32 i = 0; i < activeInputs; i++)
		{
			if (inMap[i] == info->channel)
			{
				info->isActive = ASIOTrue;
				break;
			}
		}
	}
	else
	{
		for (ASIOInt32 i = 0; i < activeOutputs; i++)
		{
			if (outMap[i] == info->channel)
			{
				info->isActive = ASIOTrue;
				break;
			}
		}
	}
	strcpy (info->name, "Sample ");
	return ASE_OK;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::createBuffers (ASIOBufferInfo* bufferInfos, ASIOInt32 numChannels, ASIOInt32 bufferSize,
                                     ASIOCallbacks* _callbacks)
{
	if (!bufferInfos || !_callbacks)
		return ASE_InvalidParameter;

	ASIOBufferInfo* info = bufferInfos;

	bool notEnoughMem = false;

	activeInputs = 0;
	activeOutputs = 0;
	blockFrames = bufferSize;
	for (ASIOInt32 i = 0; i < numChannels; i++, info++)
	{
		if (info->isInput)
		{
			if (info->channelNum < 0 || info->channelNum >= kNumInputs || activeInputs >= kNumInputs)
				goto error;
			inMap[activeInputs] = info->channelNum;
			inputBuffers[activeInputs] = new int16_t[blockFrames * 2]; // double buffer
			if (inputBuffers[activeInputs])
			{
				info->buffers[0] = inputBuffers[activeInputs];
				info->buffers[1] = inputBuffers[activeInputs] + blockFrames;
			}
			else
			{
				info->buffers[0] = info->buffers[1] = nullptr;
				notEnoughMem = true;
			}
			activeInputs++;
			if (activeInputs > kNumInputs)
			{
			error:
				disposeBuffers ();
				return ASE_InvalidParameter;
			}
		}
		else // output
		{
			if (info->channelNum < 0 || info->channelNum >= kNumOutputs || activeOutputs >= kNumOutputs)
				goto error;
			outMap[activeOutputs] = info->channelNum;
			outputBuffers[activeOutputs] = new int16_t[blockFrames * 2]; // double buffer
			if (outputBuffers[activeOutputs])
			{
				info->buffers[0] = outputBuffers[activeOutputs];
				info->buffers[1] = outputBuffers[activeOutputs] + blockFrames;
			}
			else
			{
				info->buffers[0] = info->buffers[1] = nullptr;
				notEnoughMem = true;
			}
			activeOutputs++;
			if (activeOutputs > kNumOutputs)
			{
				activeOutputs--;
				disposeBuffers ();
				return ASE_InvalidParameter;
			}
		}
	}
	if (notEnoughMem)
	{
		disposeBuffers ();
		return ASE_NoMemory;
	}

	callbacks = _callbacks;
	if (callbacks->asioMessage (kAsioSupportsTimeInfo, 0, nullptr, nullptr))
	{
		timeInfoMode = true;
		asioTime.timeInfo.speed = 1.;
		asioTime.timeInfo.systemTime.hi = asioTime.timeInfo.systemTime.lo = 0;
		asioTime.timeInfo.samplePosition.hi = asioTime.timeInfo.samplePosition.lo = 0;
		asioTime.timeInfo.sampleRate = sampleRate;
		asioTime.timeInfo.flags = kSystemTimeValid | kSamplePositionValid | kSampleRateValid;

		asioTime.timeCode.speed = 1.;
		asioTime.timeCode.timeCodeSamples.lo = asioTime.timeCode.timeCodeSamples.hi = 0;
		asioTime.timeCode.flags = kTcValid | kTcRunning;
	}
	else
		timeInfoMode = false;
	return ASE_OK;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::disposeBuffers ()
{
	callbacks = nullptr;
	stop ();

	for (ASIOInt32 i = 0; i < activeInputs; i++)
		delete[] inputBuffers[i];
	activeInputs = 0;
	for (ASIOInt32 i = 0; i < activeOutputs; i++)
		delete[] outputBuffers[i];
	activeOutputs = 0;
	return ASE_OK;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::controlPanel ()
{
	return ASE_NotPresent;
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::future (ASIOInt32 selector, void* opt) // !!! check properties
{
	auto tp = static_cast<ASIOTransportParameters*> (opt);
	(tp);
	switch (selector)
	{
		case kAsioEnableTimeCodeRead: tcRead = true; return ASE_SUCCESS;
		case kAsioDisableTimeCodeRead: tcRead = false; return ASE_SUCCESS;
		case kAsioSetInputMonitor:
			return ASE_SUCCESS; // for testing!!!
		case kAsioCanInputMonitor:
			return ASE_SUCCESS; // for testing!!!
		case kAsioCanTimeInfo: return ASE_SUCCESS;
		case kAsioCanTimeCode: return ASE_SUCCESS;
	}
	return ASE_NotPresent;
}

//-----------------------------------------------------------------------------
// private methods
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
// input
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
bool AsioSample::inputOpen ()
{
#if TESTWAVES
	sineWave = new int16_t[blockFrames];
	if (!sineWave)
	{
		strcpy (errorMessage, "ASIO Sample Driver: Out of Memory!");
		return false;
	}
	makeSine (sineWave);

	sawTooth = new int16_t[blockFrames];
	if (!sawTooth)
	{
		strcpy (errorMessage, "ASIO Sample Driver: Out of Memory!");
		return false;
	}
	makeSaw (sawTooth);
#endif // TESTWAVES

	return true;
}

//-----------------------------------------------------------------------------
#if TESTWAVES

const double pi = 3.141592654;

//-----------------------------------------------------------------------------
void AsioSample::makeSine (int16_t* wave) const
{
	double frames = (double)blockFrames;
	double f = (pi * 0.2) / frames;

	for (double i = 0; i < frames; i++)
		*wave++ = (int16_t)((double)0x7fff * sin (f * i));
}

//-----------------------------------------------------------------------------
void AsioSample::makeSaw (int16_t* wave) const
{
	double frames = (double)blockFrames;
	double f = 2. / frames;

	for (double i = 0; i < frames; i++)
		*wave++ = (int16_t)((double)0x7fff * (-1. + f * i));
}
#endif // TESTWAVES

//-----------------------------------------------------------------------------
void AsioSample::inputClose ()
{
#if TESTWAVES
	if (sineWave)
		delete[] sineWave;
	sineWave = nullptr;
	if (sawTooth)
		delete[] sawTooth;
	sawTooth = nullptr;
#endif // TESTWAVES
}

//-----------------------------------------------------------------------------
void AsioSample::input ()
{
#if TESTWAVES
	for (ASIOInt32 i = 0; i < activeInputs; i++)
	{
		if (short* in = inputBuffers[i])
		{
			if (toggle)
				in += blockFrames;
			if ((i & 1) && sawTooth)
				memcpy (in, sawTooth, static_cast<size_t> (blockFrames * 2));
			else if (sineWave)
				memcpy (in, sineWave, static_cast<size_t> (blockFrames * 2));
		}
	}
#endif // TESTWAVES
}

//-----------------------------------------------------------------------------
// output
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
bool AsioSample::outputOpen ()
{
	return true;
}

//-----------------------------------------------------------------------------
void AsioSample::outputClose ()
{
}

//-----------------------------------------------------------------------------
void AsioSample::output ()
{
}

//-----------------------------------------------------------------------------
void AsioSample::bufferSwitch ()
{
	if (started && callbacks)
	{
		getNanoSeconds (&theSystemTime); // latch system time
		input ();
		output ();
		samplePosition += blockFrames;
		if (timeInfoMode)
			bufferSwitchX ();
		else
			callbacks->bufferSwitch (toggle, ASIOFalse);
		toggle = toggle ? 0 : 1;
	}
}

//-----------------------------------------------------------------------------
// asio2 buffer switch
void AsioSample::bufferSwitchX ()
{
	getSamplePosition (&asioTime.timeInfo.samplePosition, &asioTime.timeInfo.systemTime);
	ASIOInt32 offset = toggle ? blockFrames : 0;
	(offset);
	if (tcRead)
	{ // Create a fake time code, which is 10 minutes ahead of the card's sample position
		// Please note that for simplicity here time code will wrap after 32 bit are reached
		asioTime.timeCode.timeCodeSamples.lo =
		    static_cast<ASIOInt32> (asioTime.timeInfo.samplePosition.lo + 600.0 * sampleRate);
		asioTime.timeCode.timeCodeSamples.hi = 0;
	}
	callbacks->bufferSwitchTimeInfo (&asioTime, toggle, ASIOFalse);
	asioTime.timeInfo.flags &= ~(kSampleRateChanged | kClockSourceChanged);
}

//-----------------------------------------------------------------------------
ASIOError AsioSample::outputReady ()
{
	return ASE_NotPresent;
}

//-----------------------------------------------------------------------------
double AsioSamples2double (ASIOSamples* samples)
{
	double a = static_cast<double> (samples->lo);
	if (samples->hi)
		a += static_cast<double> (samples->hi) * twoRaisedTo32;
	return a;
}
//-----------------------------------------------------------------------------
