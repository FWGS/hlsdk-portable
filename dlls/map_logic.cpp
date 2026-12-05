/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*
*	This product contains software technology licensed from Id
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc.
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/

/*
 * The entities in this file are adapted from Half-Life Featureful SDK
 * by FreeSlave: https://github.com/FreeSlave/halflife-featureful
 * See THIRD_PARTY_NOTICES.md for attribution.
 */
#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "saverestore.h"
#include "locus.h"

enum
{
	COMPARISON_TEST_EQUAL = 0,
	COMPARISON_TEST_GTE,
	COMPARISON_TEST_GREATER,
	COMPARISON_TEST_LTE,
	COMPARISON_TEST_LESS,
	COMPARISON_TEST_NOT_EQUAL,
};

class CTriggerCompare : public CPointEntity
{
public:
	int ObjectCaps() override { return CPointEntity::ObjectCaps() | FCAP_MASTER; }
	void KeyValue(KeyValueData *pkvd) override
	{
		if( FStrEq( pkvd->szKeyName, "testtype" ) )
		{
			pev->impulse = atoi( pkvd->szValue );
			pkvd->fHandled = true;
		}
		else if (FStrEq(pkvd->szKeyName, "pass_target"))
		{
			m_onComparisonPass = ALLOC_STRING(pkvd->szValue);
			pkvd->fHandled = true;
		}
		else if (FStrEq(pkvd->szKeyName, "fail_target"))
		{
			m_onComparisonFail = ALLOC_STRING(pkvd->szValue);
			pkvd->fHandled = true;
		}
		else if( FStrEq( pkvd->szKeyName, "trigger_on_equal" ) )
		{
			m_onEqual = ALLOC_STRING( pkvd->szValue );
			pkvd->fHandled = true;
		}
		else if( FStrEq( pkvd->szKeyName, "trigger_on_not_equal" ) )
		{
			m_onNotEqual = ALLOC_STRING( pkvd->szValue );
			pkvd->fHandled = true;
		}
		else if( FStrEq( pkvd->szKeyName, "trigger_on_less" ) )
		{
			m_onLessThan = ALLOC_STRING( pkvd->szValue );
			pkvd->fHandled = true;
		}
		else if( FStrEq( pkvd->szKeyName, "trigger_on_greater" ) )
		{
			m_onGreaterThan = ALLOC_STRING( pkvd->szValue );
			pkvd->fHandled = true;
		}
		else if( FStrEq( pkvd->szKeyName, "trigger_on_fail" ) )
		{
			m_onFail = ALLOC_STRING( pkvd->szValue );
			pkvd->fHandled = true;
		}
		else if( FStrEq( pkvd->szKeyName, "initial_value" ) )
		{
			if (IsLikelyNumber(pkvd->szValue))
			{
				m_value = atof( pkvd->szValue );
				m_valueIsNumber = 1;
			}
			else
			{
				m_valueSource = ALLOC_STRING(pkvd->szValue);
				m_valueIsNumber = 0;
			}
			pkvd->fHandled = true;
		}
		else if( FStrEq( pkvd->szKeyName, "compare_value" ) )
		{
			if (IsLikelyNumber(pkvd->szValue))
			{
				m_compareValue = atof( pkvd->szValue );
				m_compareValueIsNumber = 1;
			}
			else
			{
				m_compareValueSource = ALLOC_STRING(pkvd->szValue);
				m_compareValueIsNumber = 0;
			}
			pkvd->fHandled = true;
		}
		else
			CPointEntity::KeyValue( pkvd );
	}

	float CalcBaseValue(bool& success, CBaseEntity* pActivator)
	{
		return CalcValue(m_value, m_valueSource, m_valueIsNumber, success, pActivator);
	}
	float CalcCompareValue(bool& success, CBaseEntity* pActivator)
	{
		return CalcValue(m_compareValue, m_compareValueSource, m_compareValueIsNumber, success, pActivator);
	}

	void Use(CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value) override
	{
		bool valueSuccess;
		const float baseValue = CalcBaseValue(valueSuccess, pActivator);
		bool compareValueSuccess;
		const float compareValue = CalcCompareValue(compareValueSuccess, pActivator);

		if (!valueSuccess || !compareValueSuccess)
		{
			if (m_onFail)
				FireTargets(STRING(m_onFail), pActivator, this, USE_TOGGLE, 0);
			return;
		}

		const int compareResult = DoCompareValues(baseValue, compareValue);

		if (m_onComparisonPass || m_onComparisonFail)
		{
			bool passed = IsComparisonPassed(compareResult);
			if (passed && m_onComparisonPass) {
				FireTargets(STRING(m_onComparisonPass), pActivator, this, USE_TOGGLE, 0);
			}
			if (!passed && m_onComparisonFail) {
				FireTargets(STRING(m_onComparisonFail), pActivator, this, USE_TOGGLE, 0);
			}
		}

		if (compareResult == 0 && m_onEqual)
		{
			FireTargets(STRING(m_onEqual), pActivator, this, USE_TOGGLE, 0);
		}
		if (compareResult != 0 && m_onNotEqual)
		{
			FireTargets(STRING(m_onNotEqual), pActivator, this, USE_TOGGLE, 0);
		}
		if (compareResult < 0 && m_onLessThan)
		{
			FireTargets(STRING(m_onLessThan), pActivator, this, USE_TOGGLE, 0);
		}
		if (compareResult > 0 && m_onGreaterThan)
		{
			FireTargets(STRING(m_onGreaterThan), pActivator, this, USE_TOGGLE, 0);
		}
	}

	BOOL IsTriggered(CBaseEntity *pActivator) override
	{
		bool valueSuccess;
		const float baseValue = CalcBaseValue(valueSuccess, pActivator);
		bool compareValueSuccess;
		const float compareValue = CalcCompareValue(compareValueSuccess, pActivator);

		if (!valueSuccess || !compareValueSuccess) {
			return FALSE;
		}

		const int compareResult = DoCompareValues(baseValue, compareValue);
		return IsComparisonPassed(compareResult) ? TRUE : FALSE;
	}

	string_t m_onComparisonPass;
	string_t m_onComparisonFail;

	string_t m_onEqual;
	string_t m_onNotEqual;
	string_t m_onLessThan;
	string_t m_onGreaterThan;

	string_t m_onFail;
	float m_value;
	float m_compareValue;
	string_t m_valueSource;
	string_t m_compareValueSource;
	byte m_valueIsNumber;
	byte m_compareValueIsNumber;

	int Save( CSave &save ) override;
	int Restore( CRestore &restore ) override;
	static TYPEDESCRIPTION m_SaveData[];

private:
	float CalcValue(float numValue, string_t valueSource, byte valueIsNumber, bool& success, CBaseEntity* pActivator)
	{
		if (valueIsNumber)
		{
			success = true;
			return numValue;
		}
		else
		{
			float result = 0;
			success = TryCalcLocus_Ratio(pActivator, STRING(valueSource), result);
			return result;
		}
	}
	int DoCompareValues(float a, float b)
	{
		if (a == b) {
			return 0;
		} else if (a < b){
			return -1;
		} else {
			return 1;
		}
	}
	bool IsComparisonPassed(int compareResult)
	{
		bool success = false;
		switch (pev->impulse) {
		case COMPARISON_TEST_EQUAL:
			success = compareResult == 0;
			break;
		case COMPARISON_TEST_GREATER:
			success = compareResult > 0;
			break;
		case COMPARISON_TEST_GTE:
			success = compareResult >= 0;
			break;
		case COMPARISON_TEST_LESS:
			success = compareResult < 0;
			break;
		case COMPARISON_TEST_LTE:
			success = compareResult <= 0;
			break;
		case COMPARISON_TEST_NOT_EQUAL:
			success = compareResult != 0;
			break;
		default:
			ALERT(at_error, "Unknown test type in %s: %d\n", STRING(pev->classname), pev->impulse);
			break;
		}
		return success;
	}
};

LINK_ENTITY_TO_CLASS( trigger_compare, CTriggerCompare )

TYPEDESCRIPTION	CTriggerCompare::m_SaveData[] =
{
	DEFINE_FIELD( CTriggerCompare, m_onComparisonPass, FIELD_STRING ),
	DEFINE_FIELD( CTriggerCompare, m_onComparisonFail, FIELD_STRING ),
	DEFINE_FIELD( CTriggerCompare, m_onEqual, FIELD_STRING ),
	DEFINE_FIELD( CTriggerCompare, m_onNotEqual, FIELD_STRING ),
	DEFINE_FIELD( CTriggerCompare, m_onLessThan, FIELD_STRING ),
	DEFINE_FIELD( CTriggerCompare, m_onGreaterThan, FIELD_STRING ),
	DEFINE_FIELD( CTriggerCompare, m_onFail, FIELD_STRING ),
	DEFINE_FIELD( CTriggerCompare, m_value, FIELD_FLOAT ),
	DEFINE_FIELD( CTriggerCompare, m_compareValue, FIELD_FLOAT ),
	DEFINE_FIELD( CTriggerCompare, m_valueSource, FIELD_STRING ),
	DEFINE_FIELD( CTriggerCompare, m_compareValueSource, FIELD_STRING ),
	DEFINE_FIELD( CTriggerCompare, m_valueIsNumber, FIELD_CHARACTER ),
	DEFINE_FIELD( CTriggerCompare, m_compareValueIsNumber, FIELD_CHARACTER ),
};
IMPLEMENT_SAVERESTORE( CTriggerCompare, CPointEntity )

class CTriggerEntityIterator : public CPointEntity
{
public:
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value ) override;
	void KeyValue( KeyValueData *pkvd ) override;

	int Save( CSave &save ) override;
	int Restore( CRestore &restore ) override;

	static TYPEDESCRIPTION m_SaveData[];

	void Iterate(CBaseEntity* pEntity);

	string_t m_nameFilter;
	string_t m_classnameFilter;
	short m_statusFilter;
	short m_triggerState;
	string_t m_triggerAfterRun;
	int m_maxRuns;
};

LINK_ENTITY_TO_CLASS( trigger_entity_iterator, CTriggerEntityIterator )

TYPEDESCRIPTION	CTriggerEntityIterator::m_SaveData[] =
{
	DEFINE_FIELD( CTriggerEntityIterator, m_nameFilter, FIELD_STRING ),
	DEFINE_FIELD( CTriggerEntityIterator, m_classnameFilter, FIELD_STRING ),
	DEFINE_FIELD( CTriggerEntityIterator, m_statusFilter, FIELD_SHORT ),
	DEFINE_FIELD( CTriggerEntityIterator, m_triggerState, FIELD_SHORT ),
	DEFINE_FIELD( CTriggerEntityIterator, m_triggerAfterRun, FIELD_STRING ),
	DEFINE_FIELD( CTriggerEntityIterator, m_maxRuns, FIELD_INTEGER ),
};

IMPLEMENT_SAVERESTORE( CTriggerEntityIterator, CPointEntity )

void CTriggerEntityIterator::KeyValue(KeyValueData *pkvd)
{
	if (FStrEq(pkvd->szKeyName, "name_filter"))
	{
		m_nameFilter = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = true;
	}
	else if (FStrEq(pkvd->szKeyName, "classname_filter"))
	{
		m_classnameFilter = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = true;
	}
	else if (FStrEq(pkvd->szKeyName, "status_filter"))
	{
		m_statusFilter = (short)atoi( pkvd->szValue );
		pkvd->fHandled = true;
	}
	else if (FStrEq(pkvd->szKeyName, "triggerstate"))
	{
		m_triggerState = (short)atoi( pkvd->szValue );
		pkvd->fHandled = true;
	}
	else if (FStrEq(pkvd->szKeyName, "trigger_after_run"))
	{
		m_triggerAfterRun = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = true;
	}
	else if (FStrEq(pkvd->szKeyName, "maximum_runs"))
	{
		m_maxRuns = atoi( pkvd->szValue );
		pkvd->fHandled = true;
	}
	else
		CPointEntity::KeyValue( pkvd );
}

void CTriggerEntityIterator::Use(CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value)
{
	CBaseEntity *pEntity;
	if (!FStringNull(m_nameFilter))
	{
		pEntity = NULL;
		while ( (pEntity = UTIL_FindEntityByTargetname( pEntity, STRING( m_nameFilter ) )) != NULL )
		{
			if (FStringNull(m_classnameFilter) || FClassnameIs(pEntity->pev, STRING(m_classnameFilter)))
			{
				Iterate(pEntity);
			}
		}
	}
	else if (!FStringNull(m_classnameFilter))
	{
		pEntity = NULL;
		while ( (pEntity = UTIL_FindEntityByClassname( pEntity, STRING( m_classnameFilter ) )) != NULL )
		{
			if (FStringNull(m_nameFilter) ||
					(!FStringNull(pEntity->pev->targetname) && FStrEq(STRING(pEntity->pev->targetname), STRING(m_nameFilter))) )
			{
				Iterate(pEntity);
			}
		}
	}

	if (!FStringNull(m_triggerAfterRun))
	{
		FireTargets(STRING(m_triggerAfterRun), pActivator, this, USE_TOGGLE, 0);
	}

	if (m_maxRuns > 0)
	{
		m_maxRuns--;
		if (m_maxRuns == 0)
			UTIL_Remove(this);
	}
}

void CTriggerEntityIterator::Iterate(CBaseEntity *pEntity)
{
	if (m_statusFilter)
	{
		if (m_statusFilter == 1)
		{
			if (pEntity->pev->deadflag != DEAD_NO)
				return;
		}
		else if (m_statusFilter == 2)
		{
			if (pEntity->pev->deadflag == DEAD_NO)
				return;
		}
	}

	USE_TYPE useType;
	switch (m_triggerState) {
	case 0:
		useType = USE_OFF;
		break;
	case 1:
		useType = USE_ON;
		break;
	default:
		useType = USE_TOGGLE;
		break;
	}
	SUB_UseTargets(pEntity, useType, 0);
}
