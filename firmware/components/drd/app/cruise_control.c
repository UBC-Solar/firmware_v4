/**
 * @file    cruise_control.c
 * @brief   This file handles the cruise states for our system.
 *
 * This file handles the entry and exit conditions for cruise control.
 *
 * @author Shlok Lande
 * @date Nov 25 2026
 */

/* INCLUDES */
#include "cruise_control.h"
#include <stddef.h>
#include "debug_io.h"

static CruiseState s_state = CRUISE_OFF;

/* FUNCTION DECLARATIONS */
/**
 * @brief Checks whether a cruise setpoint is within the allowed range.
 * @param setpoint_kmh Requested cruise setpoint in km/h.
 * @return True if CRUISE_SETPOINT_MIN_KMH <= setpoint_kmh <= CRUISE_SETPOINT_MAX_KMH.
 */
 static bool SetpointValid(float setpoint_kmh);

 /**
  * @brief Checks whether cruise is allowed to engage this cycle.
  *
  * Requires speed at or above CRUISE_ENGAGE_MIN_KMH, brake off, fresh speed data,
  * and a valid setpoint.
  *
  * @param in Pointer to this cycle's cruise inputs.
  * @return True if all engage conditions are met.
  */
 static bool CanEngage(const CruiseInputs* in);
 
 /**
  * @brief Checks whether active cruise must exit this cycle.
  *
  * Exits on brake, cruise disabled, stale speed data, speed below CRUISE_EXIT_MIN_KMH,
  * or an invalid setpoint.
  *
  * @param in Pointer to this cycle's cruise inputs.
  * @return True if any exit condition is met.
  */
 static bool ShouldExit(const CruiseInputs* in);

static bool SetpointValid(float setpoint_kmh)
{
    return (setpoint_kmh >= CRUISE_SETPOINT_MIN_KMH) && (setpoint_kmh <= CRUISE_SETPOINT_MAX_KMH);
}

static bool CanEngage(const CruiseInputs* in)
{

    return (in->speed_kmh >= CRUISE_ENGAGE_MIN_KMH) &&
           !in->brake_on &&
           !in->speed_stale &&
           //!in->fault_or_estop &&
           SetpointValid(in->setpoint_kmh);
}

static bool ShouldExit(const CruiseInputs* in)
{

    return in->brake_on ||
           !in->cruise_flag ||
           in->speed_stale ||
           //in->fault_or_estop ||
           (in->speed_kmh < CRUISE_EXIT_MIN_KMH) ||
           !SetpointValid(in->setpoint_kmh);
    // TODO: pedal override?
}

void CruiseControlReset(void)
{
    // clear the integral here, gotta do ts after looking at the PI loop
}

CruiseOutputs CruiseControlFSM(const CruiseInputs* in)
{
    CruiseOutputs out = {
        .state     = s_state,
        .accel_dac = CRUISE_DAC_OFF,
        .regen_dac = CRUISE_DAC_OFF,
    };

    if (in == NULL)
    {
        return out;
    }

    switch (s_state)
    {
    case CRUISE_OFF:
        if (in->cruise_flag && CanEngage(in)){
            s_state = CRUISE_ACTIVE;
        }
        break;

    case CRUISE_ACTIVE:
        if (ShouldExit(in)){
            CruiseControlReset();
            s_state = CRUISE_OFF;
        }
        break;

    default:
        s_state = CRUISE_OFF;
        break;
    }

    out.state = s_state; //No DAC values being updated yet, will add that when PI loop is brought into this branch
    return out;
}