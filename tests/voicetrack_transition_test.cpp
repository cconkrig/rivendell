// voicetrack_transition_test.cpp
//
// Regression tests for Voice Tracker transition calculations.
//
//   This program is free software; you can redistribute it and/or modify
//   it under the terms of the GNU General Public License version 2 as
//   published by the Free Software Foundation.
//
//   This program is distributed in the hope that it will be useful,
//   but WITHOUT ANY WARRANTY; without even the implied warranty of
//   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//   GNU General Public License for more details.
//
//   You should have received a copy of the GNU General Public
//   License along with this program; if not, write to the Free Software
//   Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.

#include <stdio.h>

#include "rdvoicetracktransition.h"

struct TransitionCase {
  const char *name;
  int voice_start_point;
  int voice_end_point;
  int incoming_start_point;
  int incoming_talk_end_point;
  int expected_segue_start_point;
};

int main()
{
  TransitionCase cases[]={
    {"fresh-recording-zero-start",0,8000,0,2000,6000},
    {"nonzero-incoming-just-before-intro",1000,8000,3000,3999,7001},
    {"nonzero-incoming-at-intro",1000,8000,3000,4000,7000},
    {"nonzero-incoming-just-after-intro",1000,8000,3000,4001,6999},
    {"intro-equals-voice-duration",1000,8000,500,7500,1000},
    {"no-post-marker",1000,8000,3000,-1,8000},
    {"voice-start-clamp",1000,8000,3000,11000,1010}
  };

  for(unsigned i=0;i<(sizeof(cases)/sizeof(cases[0]));i++) {
    int segue_start=RDVoiceTrackTransition::postSegueStartPoint(
	 cases[i].voice_start_point,cases[i].voice_end_point,
	 cases[i].incoming_start_point,cases[i].incoming_talk_end_point);
    if(segue_start!=cases[i].expected_segue_start_point) {
      fprintf(stderr,"%s: expected %d, got %d\n",cases[i].name,
	      cases[i].expected_segue_start_point,segue_start);
      return 1;
    }
  }
  return 0;
}
