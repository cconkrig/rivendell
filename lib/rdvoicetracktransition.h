// rdvoicetracktransition.h
//
// Helpers for calculating Voice Tracker transition markers.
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

#ifndef RDVOICETRACKTRANSITION_H
#define RDVOICETRACKTRANSITION_H

class RDVoiceTrackTransition
{
 public:
  static int postSegueStartPoint(int voice_start_point,int voice_end_point,
				 int incoming_start_point,int incoming_talk_end_point)
  {
    // All four markers are absolute positions in their respective cuts.
    int talk_end=incoming_talk_end_point;
    if(talk_end<incoming_start_point) {
      talk_end=incoming_start_point;
    }
    int segue_start=voice_end_point-(talk_end-incoming_start_point);
    if(segue_start<voice_start_point) {
      segue_start=voice_start_point+10;
    }
    if(segue_start>voice_end_point) {
      segue_start=voice_end_point-10;
    }
    return segue_start;
  }
};

#endif  // RDVOICETRACKTRANSITION_H
