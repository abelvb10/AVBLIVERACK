//------------------------------------------------------------------------
// Project     : ASIO SDK
//
// Category    : Helpers
// Filename    : driver/asiosample/linuxtimer.cpp
// Created by  : Steinberg, 11/2026
// Description : Steinberg Audio Stream I/O Sample
// 	sample implementation of asio.
// 	time manager irq
//	**** Linux specific ****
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

#include "asiosmpl.h"
#include <signal.h>
#include <string.h>
#include <time.h>

static AsioSample* theSound = nullptr;
static timer_t periodicTimer {0};

#define MSEC_TO_NSEC(msec) (msec * 1000000)
#define SEC_TO_NSEC(sec) (sec * 1000000000)

//------------------------------------------------------------------------------------------
void timerThread (union sigval /*arg*/)
{
	if (theSound)
		theSound->bufferSwitch ();
}

//------------------------------------------------------------------------------------------
void getNanoSeconds (ASIOTimeStamp* asioTimeStamp)
{
	if (!asioTimeStamp)
		return;

	struct timespec ts;
	clock_gettime (CLOCK_MONOTONIC, &ts);
	const unsigned long nanoSeconds =
	    (unsigned long)(SEC_TO_NSEC (ts.tv_sec)) + (unsigned long)(ts.tv_nsec);

	asioTimeStamp->hi = (ASIOUInt32)(nanoSeconds >> 32);
	asioTimeStamp->lo = (ASIOUInt32)nanoSeconds;
}

//-----------------------------------------------------------------------------
void AsioSample::timerOn ()
{
	struct sigevent sigevt;
	sigevt.sigev_notify = SIGEV_THREAD;
	sigevt.sigev_notify_attributes = NULL;
	sigevt.sigev_notify_function = timerThread;

	if (timer_create (CLOCK_MONOTONIC, &sigevt, &periodicTimer))
		return;

	struct itimerspec tspec;
	tspec.it_value.tv_sec = 0L;
	tspec.it_value.tv_nsec = MSEC_TO_NSEC (milliSeconds);
	tspec.it_interval.tv_sec = 0L;
	tspec.it_interval.tv_nsec = MSEC_TO_NSEC (milliSeconds);

	if (timer_settime (periodicTimer, 0, &tspec, NULL))
		return;

	theSound = this;
}

//-----------------------------------------------------------------------------
void AsioSample::timerOff ()
{
	timer_delete (periodicTimer);
	theSound = nullptr;
}
