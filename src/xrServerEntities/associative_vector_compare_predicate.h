////////////////////////////////////////////////////////////////////////////
//	Module 		: associative_vector_compare_predicate.h
//	Created 	: 14.10.2005
//  Modified 	: 14.10.2005
//	Author		: Dmitriy Iassenev
//	Description : associative vector compare predicate template class
////////////////////////////////////////////////////////////////////////////

#pragma once

template <
	typename _key_type_param,
	typename _data_type_param,
	typename _compare_predicate_type_param
>
class associative_vector_compare_predicate : public _compare_predicate_type_param
{
private:
	typedef _compare_predicate_type_param inherited;

public:
	typedef _key_type_param _key_type;
	typedef _data_type_param _data_type;
	typedef _compare_predicate_type_param _compare_predicate_type;

public:
	typedef std::pair<_key_type, _data_type> value_type;

public:
	IC associative_vector_compare_predicate();
	IC associative_vector_compare_predicate(const _compare_predicate_type& compare_predicate);
	IC bool operator()(const _key_type& lhs, const _key_type& rhs) const;
	IC bool operator()(const value_type& lhs, const value_type& rhs) const;
	IC bool operator()(const value_type& lhs, const _key_type& rhs) const;
	IC bool operator()(const _key_type& lhs, const value_type& rhs) const;
};

#include "associative_vector_compare_predicate_inline.h"
