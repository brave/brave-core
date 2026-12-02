/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.autofill;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.when;

import android.app.assist.AssistStructure;
import android.app.assist.AssistStructure.ViewNode;
import android.app.assist.AssistStructure.WindowNode;
import android.util.Pair;
import android.view.View;
import android.view.ViewStructure.HtmlInfo;
import android.view.autofill.AutofillId;
import android.view.inputmethod.EditorInfo;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

import java.util.Collections;
import java.util.HashMap;
import java.util.Map;

/** Unit tests for pure methods in {@link BraveAutofillViewStructureParser}. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class BraveAutofillViewStructureParserUnitTest {

    private static Map<String, AutofillId> mapWithKeys(String... keys) {
        Map<String, AutofillId> map = new HashMap<>();
        for (int i = 0; i < keys.length; i++) {
            map.put(keys[i], new AutofillId(i + 1));
        }
        return map;
    }

    // --- hasAddressFields ---

    @Test
    public void hasAddressFields_withPostalAddress_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.hasAddressFields(
                        mapWithKeys(View.AUTOFILL_HINT_POSTAL_ADDRESS)));
    }

    @Test
    public void hasAddressFields_withName_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.hasAddressFields(
                        mapWithKeys(View.AUTOFILL_HINT_NAME)));
    }

    @Test
    public void hasAddressFields_withFirstName_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.hasAddressFields(
                        mapWithKeys(BraveAutofillViewStructureParser.HINT_FIRST_NAME)));
    }

    @Test
    public void hasAddressFields_withEmail_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.hasAddressFields(
                        mapWithKeys(View.AUTOFILL_HINT_EMAIL_ADDRESS)));
    }

    @Test
    public void hasAddressFields_withPhone_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.hasAddressFields(
                        mapWithKeys(View.AUTOFILL_HINT_PHONE)));
    }

    @Test
    public void hasAddressFields_withPostalCode_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.hasAddressFields(
                        mapWithKeys(View.AUTOFILL_HINT_POSTAL_CODE)));
    }

    @Test
    public void hasAddressFields_withCity_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.hasAddressFields(
                        mapWithKeys(BraveAutofillViewStructureParser.HINT_CITY)));
    }

    @Test
    public void hasAddressFields_withState_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.hasAddressFields(
                        mapWithKeys(BraveAutofillViewStructureParser.HINT_STATE)));
    }

    @Test
    public void hasAddressFields_withCountry_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.hasAddressFields(
                        mapWithKeys(BraveAutofillViewStructureParser.HINT_COUNTRY)));
    }

    @Test
    public void hasAddressFields_withCompany_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.hasAddressFields(
                        mapWithKeys(BraveAutofillViewStructureParser.HINT_COMPANY)));
    }

    @Test
    public void hasAddressFields_emptyMap_returnsFalse() {
        assertFalse(BraveAutofillViewStructureParser.hasAddressFields(new HashMap<>()));
    }

    @Test
    public void hasAddressFields_withPasswordOnly_returnsFalse() {
        assertFalse(
                BraveAutofillViewStructureParser.hasAddressFields(
                        mapWithKeys(View.AUTOFILL_HINT_PASSWORD)));
    }

    // --- mapAutofillHint: Android standard hints ---

    @Test
    public void mapAutofillHint_androidNameHint_passesThrough() {
        assertEquals(
                View.AUTOFILL_HINT_NAME,
                BraveAutofillViewStructureParser.mapAutofillHint(View.AUTOFILL_HINT_NAME));
    }

    @Test
    public void mapAutofillHint_androidEmailHint_passesThrough() {
        assertEquals(
                View.AUTOFILL_HINT_EMAIL_ADDRESS,
                BraveAutofillViewStructureParser.mapAutofillHint(View.AUTOFILL_HINT_EMAIL_ADDRESS));
    }

    @Test
    public void mapAutofillHint_androidPhoneHint_passesThrough() {
        assertEquals(
                View.AUTOFILL_HINT_PHONE,
                BraveAutofillViewStructureParser.mapAutofillHint(View.AUTOFILL_HINT_PHONE));
    }

    @Test
    public void mapAutofillHint_androidPasswordHint_passesThrough() {
        assertEquals(
                View.AUTOFILL_HINT_PASSWORD,
                BraveAutofillViewStructureParser.mapAutofillHint(View.AUTOFILL_HINT_PASSWORD));
    }

    // --- mapAutofillHint: W3C tokens ---

    @Test
    public void mapAutofillHint_w3cGivenName_returnsFirstName() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_FIRST_NAME,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_GIVEN_NAME));
    }

    @Test
    public void mapAutofillHint_w3cFamilyName_returnsLastName() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_LAST_NAME,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_FAMILY_NAME));
    }

    @Test
    public void mapAutofillHint_w3cAdditionalName_returnsMiddleName() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_MIDDLE_NAME,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_ADDITIONAL_NAME));
    }

    @Test
    public void mapAutofillHint_w3cStreetAddress_returnsPostalAddress() {
        assertEquals(
                View.AUTOFILL_HINT_POSTAL_ADDRESS,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_STREET_ADDRESS));
    }

    @Test
    public void mapAutofillHint_w3cAddressLine1_returnsPostalAddress() {
        assertEquals(
                View.AUTOFILL_HINT_POSTAL_ADDRESS,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_ADDRESS_LINE1));
    }

    @Test
    public void mapAutofillHint_w3cAddressLine2_returnsAddressLine2() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_ADDRESS_LINE2,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_ADDRESS_LINE2));
    }

    @Test
    public void mapAutofillHint_w3cPostalCode_returnsPostalCode() {
        assertEquals(
                View.AUTOFILL_HINT_POSTAL_CODE,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_POSTAL_CODE));
    }

    @Test
    public void mapAutofillHint_w3cOrganization_returnsCompany() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_COMPANY,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_ORGANIZATION));
    }

    @Test
    public void mapAutofillHint_w3cTel_returnsPhone() {
        assertEquals(
                View.AUTOFILL_HINT_PHONE,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_TEL));
    }

    @Test
    public void mapAutofillHint_w3cTelNational_returnsPhone() {
        assertEquals(
                View.AUTOFILL_HINT_PHONE,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_TEL_NATIONAL));
    }

    @Test
    public void mapAutofillHint_w3cAddressLevel1_returnsState() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_STATE,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_ADDRESS_LEVEL1));
    }

    @Test
    public void mapAutofillHint_w3cAddressLevel2_returnsCity() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_CITY,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_ADDRESS_LEVEL2));
    }

    @Test
    public void mapAutofillHint_w3cCountry_returnsCountry() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_COUNTRY,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_COUNTRY));
    }

    @Test
    public void mapAutofillHint_w3cCountryName_returnsCountry() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_COUNTRY,
                BraveAutofillViewStructureParser.mapAutofillHint(
                        BraveAutofillViewStructureParser.W3C_COUNTRY_NAME));
    }

    @Test
    public void mapAutofillHint_unknownHint_returnsNull() {
        assertNull(BraveAutofillViewStructureParser.mapAutofillHint("some-unknown-hint"));
    }

    // --- mapComputedAutofillHint ---

    @Test
    public void mapComputedAutofillHint_nameFull_returnsName() {
        assertEquals(
                View.AUTOFILL_HINT_NAME,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_NAME_FULL));
    }

    @Test
    public void mapComputedAutofillHint_nameFirst_returnsFirstName() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_FIRST_NAME,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_NAME_FIRST));
    }

    @Test
    public void mapComputedAutofillHint_nameMiddle_returnsMiddleName() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_MIDDLE_NAME,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_NAME_MIDDLE));
    }

    @Test
    public void mapComputedAutofillHint_nameMiddleInitial_returnsMiddleName() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_MIDDLE_NAME,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_NAME_MIDDLE_INITIAL));
    }

    @Test
    public void mapComputedAutofillHint_nameLast_returnsLastName() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_LAST_NAME,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_NAME_LAST));
    }

    @Test
    public void mapComputedAutofillHint_nameLastFirst_returnsLastName() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_LAST_NAME,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_NAME_LAST_FIRST));
    }

    @Test
    public void mapComputedAutofillHint_emailAddress_returnsEmail() {
        assertEquals(
                View.AUTOFILL_HINT_EMAIL_ADDRESS,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_EMAIL_ADDRESS));
    }

    @Test
    public void mapComputedAutofillHint_phoneHomeWholeNumber_returnsPhone() {
        assertEquals(
                View.AUTOFILL_HINT_PHONE,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_PHONE_HOME_WHOLE_NUMBER));
    }

    @Test
    public void mapComputedAutofillHint_addressHomeLine1_returnsPostalAddress() {
        assertEquals(
                View.AUTOFILL_HINT_POSTAL_ADDRESS,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_ADDRESS_HOME_LINE1));
    }

    @Test
    public void mapComputedAutofillHint_addressHomeStreetAddress_returnsPostalAddress() {
        assertEquals(
                View.AUTOFILL_HINT_POSTAL_ADDRESS,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_ADDRESS_HOME_STREET_ADDRESS));
    }

    @Test
    public void mapComputedAutofillHint_addressHomeLine2_returnsAddressLine2() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_ADDRESS_LINE2,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_ADDRESS_HOME_LINE2));
    }

    @Test
    public void mapComputedAutofillHint_addressHomeCity_returnsCity() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_CITY,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_ADDRESS_HOME_CITY));
    }

    @Test
    public void mapComputedAutofillHint_addressHomeState_returnsState() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_STATE,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_ADDRESS_HOME_STATE));
    }

    @Test
    public void mapComputedAutofillHint_addressHomeZip_returnsPostalCode() {
        assertEquals(
                View.AUTOFILL_HINT_POSTAL_CODE,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_ADDRESS_HOME_ZIP));
    }

    @Test
    public void mapComputedAutofillHint_addressHomeCountry_returnsCountry() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_COUNTRY,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_ADDRESS_HOME_COUNTRY));
    }

    @Test
    public void mapComputedAutofillHint_companyName_returnsCompany() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_COMPANY,
                BraveAutofillViewStructureParser.mapComputedAutofillHint(
                        BraveAutofillViewStructureParser.COMPUTED_COMPANY_NAME));
    }

    @Test
    public void mapComputedAutofillHint_null_returnsNull() {
        assertNull(BraveAutofillViewStructureParser.mapComputedAutofillHint(null));
    }

    @Test
    public void mapComputedAutofillHint_unknownValue_returnsNull() {
        assertNull(BraveAutofillViewStructureParser.mapComputedAutofillHint("UNKNOWN_FIELD_TYPE"));
    }

    // --- isOmnibox ---

    @Test
    public void isOmnibox_uriInputType_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.isOmnibox(
                        EditorInfo.TYPE_CLASS_TEXT | EditorInfo.TYPE_TEXT_VARIATION_URI));
    }

    @Test
    public void isOmnibox_postalAddressInputType_returnsFalse() {
        // Variation values are not flags: TYPE_TEXT_VARIATION_POSTAL_ADDRESS (0x70) contains the
        // bits of TYPE_TEXT_VARIATION_URI (0x10), so they must be compared after masking.
        assertFalse(
                BraveAutofillViewStructureParser.isOmnibox(
                        EditorInfo.TYPE_CLASS_TEXT
                                | EditorInfo.TYPE_TEXT_VARIATION_POSTAL_ADDRESS));
    }

    @Test
    public void isOmnibox_webEmailInputType_returnsFalse() {
        assertFalse(
                BraveAutofillViewStructureParser.isOmnibox(
                        EditorInfo.TYPE_CLASS_TEXT
                                | EditorInfo.TYPE_TEXT_VARIATION_WEB_EMAIL_ADDRESS));
    }

    @Test
    public void isOmnibox_plainTextInputType_returnsFalse() {
        assertFalse(BraveAutofillViewStructureParser.isOmnibox(EditorInfo.TYPE_CLASS_TEXT));
    }

    // --- inferHint ---

    @Test
    public void inferHint_postalAddressInputType_returnsPostalAddress() {
        // The postal-address input type must not be mistaken for the URL bar — see isOmnibox.
        assertEquals(
                View.AUTOFILL_HINT_POSTAL_ADDRESS,
                BraveAutofillViewStructureParser.inferHint(
                        EditorInfo.TYPE_CLASS_TEXT | EditorInfo.TYPE_TEXT_VARIATION_POSTAL_ADDRESS,
                        "address_line_1"));
    }

    @Test
    public void inferHint_uriInputType_returnsNull() {
        assertNull(
                BraveAutofillViewStructureParser.inferHint(
                        EditorInfo.TYPE_CLASS_TEXT | EditorInfo.TYPE_TEXT_VARIATION_URI,
                        "address"));
    }

    @Test
    public void inferHint_unrecognizedText_returnsNull() {
        // Null lets getHint() fall through to the HTML/computed-hint layer. Any non-null value
        // here would end classification for the node before that layer runs.
        assertNull(BraveAutofillViewStructureParser.inferHint(EditorInfo.TYPE_CLASS_TEXT, "notes"));
    }

    @Test
    public void inferHint_null_returnsNull() {
        assertNull(BraveAutofillViewStructureParser.inferHint(EditorInfo.TYPE_CLASS_TEXT, null));
    }

    @Test
    public void inferHint_labelText_returnsNull() {
        assertNull(
                BraveAutofillViewStructureParser.inferHint(
                        EditorInfo.TYPE_CLASS_TEXT, "address_label"));
    }

    @Test
    public void inferHint_emailKeyword_returnsEmail() {
        assertEquals(
                View.AUTOFILL_HINT_EMAIL_ADDRESS,
                BraveAutofillViewStructureParser.inferHint(
                        EditorInfo.TYPE_CLASS_TEXT, "Enter your email"));
    }

    @Test
    public void inferHint_cityKeyword_returnsCity() {
        assertEquals(
                BraveAutofillViewStructureParser.HINT_CITY,
                BraveAutofillViewStructureParser.inferHint(EditorInfo.TYPE_CLASS_TEXT, "City"));
    }

    // --- isSaveableAddressForm ---

    @Test
    public void isSaveableAddressForm_emailAndPassword_returnsFalse() {
        assertFalse(
                BraveAutofillViewStructureParser.isSaveableAddressForm(
                        mapWithKeys(
                                View.AUTOFILL_HINT_EMAIL_ADDRESS, View.AUTOFILL_HINT_PASSWORD)));
    }

    @Test
    public void isSaveableAddressForm_nameCompanyAndPhone_returnsFalse() {
        // A contact editor: personal details, no address component anywhere.
        assertFalse(
                BraveAutofillViewStructureParser.isSaveableAddressForm(
                        mapWithKeys(
                                View.AUTOFILL_HINT_NAME,
                                BraveAutofillViewStructureParser.HINT_COMPANY,
                                View.AUTOFILL_HINT_PHONE)));
    }

    @Test
    public void isSaveableAddressForm_noFields_returnsFalse() {
        assertFalse(BraveAutofillViewStructureParser.isSaveableAddressForm(mapWithKeys()));
    }

    @Test
    public void isSaveableAddressForm_streetAndCity_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.isSaveableAddressForm(
                        mapWithKeys(
                                View.AUTOFILL_HINT_POSTAL_ADDRESS,
                                BraveAutofillViewStructureParser.HINT_CITY)));
    }

    @Test
    public void isSaveableAddressForm_streetAndCityWithPassword_returnsTrue() {
        // Two components is a real address form even on a registration screen.
        assertTrue(
                BraveAutofillViewStructureParser.isSaveableAddressForm(
                        mapWithKeys(
                                View.AUTOFILL_HINT_POSTAL_ADDRESS,
                                BraveAutofillViewStructureParser.HINT_CITY,
                                View.AUTOFILL_HINT_PASSWORD)));
    }

    @Test
    public void isSaveableAddressForm_postalCodeOnly_returnsFalse() {
        assertFalse(
                BraveAutofillViewStructureParser.isSaveableAddressForm(
                        mapWithKeys(View.AUTOFILL_HINT_POSTAL_CODE)));
    }

    @Test
    public void isSaveableAddressForm_postalCodeAndName_returnsTrue() {
        assertTrue(
                BraveAutofillViewStructureParser.isSaveableAddressForm(
                        mapWithKeys(View.AUTOFILL_HINT_POSTAL_CODE, View.AUTOFILL_HINT_NAME)));
    }

    @Test
    public void isSaveableAddressForm_postalCodeAndNameWithPassword_returnsFalse() {
        // One component is not enough to override a sign-in screen.
        assertFalse(
                BraveAutofillViewStructureParser.isSaveableAddressForm(
                        mapWithKeys(
                                View.AUTOFILL_HINT_POSTAL_CODE,
                                View.AUTOFILL_HINT_NAME,
                                View.AUTOFILL_HINT_PASSWORD)));
    }

    // --- isNodeVisible ---

    private static ViewNode mockNode(int visibility, int width, int height) {
        ViewNode node = mock(ViewNode.class);
        when(node.getVisibility()).thenReturn(visibility);
        when(node.getWidth()).thenReturn(width);
        when(node.getHeight()).thenReturn(height);
        return node;
    }

    private static ViewNode mockField(String autofillHint) {
        ViewNode node = mockNode(View.VISIBLE, 100, 40);
        when(node.getAutofillHints()).thenReturn(new String[] {autofillHint});
        when(node.getAutofillId()).thenReturn(new AutofillId(autofillHint.hashCode()));
        return node;
    }

    private static ViewNode mockContainer(ViewNode... children) {
        ViewNode node = mockNode(View.VISIBLE, 1000, 1000);
        when(node.getChildCount()).thenReturn(children.length);
        for (int i = 0; i < children.length; i++) {
            when(node.getChildAt(i)).thenReturn(children[i]);
        }
        return node;
    }

    private static Map<String, AutofillId> findFields(ViewNode root) {
        AssistStructure structure = mock(AssistStructure.class);
        WindowNode windowNode = mock(WindowNode.class);
        when(windowNode.getRootViewNode()).thenReturn(root);
        when(windowNode.getWidth()).thenReturn(1000);
        when(windowNode.getHeight()).thenReturn(2000);
        when(structure.getWindowNodeCount()).thenReturn(1);
        when(structure.getWindowNodeAt(0)).thenReturn(windowNode);
        return BraveAutofillViewStructureParser.findAutofillableFields(structure, new HashMap<>());
    }

    private static void setHtmlVisibility(ViewNode node, String value) {
        HtmlInfo htmlInfo = mock(HtmlInfo.class);
        Pair<String, String> attr = new Pair<String, String>("visibility", value);
        when(htmlInfo.getAttributes()).thenReturn(Collections.singletonList(attr));
        when(node.getHtmlInfo()).thenReturn(htmlInfo);
    }

    @Test
    public void isNodeVisible_visibleNormalSizeInBounds_returnsTrue() {
        ViewNode node = mockNode(View.VISIBLE, 100, 40);
        assertTrue(BraveAutofillViewStructureParser.isNodeVisible(node, 10, 10, 1000, 2000));
    }

    @Test
    public void isNodeVisible_invisibleVisibility_returnsFalse() {
        ViewNode node = mockNode(View.INVISIBLE, 100, 40);
        assertFalse(BraveAutofillViewStructureParser.isNodeVisible(node, 10, 10, 1000, 2000));
    }

    @Test
    public void isNodeVisible_goneVisibility_returnsFalse() {
        ViewNode node = mockNode(View.GONE, 100, 40);
        assertFalse(BraveAutofillViewStructureParser.isNodeVisible(node, 10, 10, 1000, 2000));
    }

    @Test
    public void isNodeVisible_tooNarrow_returnsFalse() {
        // Below the 10px minimum (the 1px-hidden-field trick).
        ViewNode node = mockNode(View.VISIBLE, 9, 40);
        assertFalse(BraveAutofillViewStructureParser.isNodeVisible(node, 10, 10, 1000, 2000));
    }

    @Test
    public void isNodeVisible_tooShort_returnsFalse() {
        ViewNode node = mockNode(View.VISIBLE, 100, 9);
        assertFalse(BraveAutofillViewStructureParser.isNodeVisible(node, 10, 10, 1000, 2000));
    }

    @Test
    public void isNodeVisible_entirelyOffLeftEdge_returnsFalse() {
        ViewNode node = mockNode(View.VISIBLE, 40, 40);
        assertFalse(BraveAutofillViewStructureParser.isNodeVisible(node, -100, 10, 1000, 2000));
    }

    @Test
    public void isNodeVisible_entirelyOffTopEdge_returnsFalse() {
        ViewNode node = mockNode(View.VISIBLE, 40, 40);
        assertFalse(BraveAutofillViewStructureParser.isNodeVisible(node, 10, -100, 1000, 2000));
    }

    @Test
    public void isNodeVisible_partiallyOffLeftEdge_returnsTrue() {
        // Still intersects the window, unlike the fully-off-screen case above.
        ViewNode node = mockNode(View.VISIBLE, 40, 40);
        assertTrue(BraveAutofillViewStructureParser.isNodeVisible(node, -10, 10, 1000, 2000));
    }

    @Test
    public void isNodeVisible_beyondWindowRight_returnsFalse() {
        ViewNode node = mockNode(View.VISIBLE, 40, 40);
        assertFalse(BraveAutofillViewStructureParser.isNodeVisible(node, 1000, 10, 1000, 2000));
    }

    @Test
    public void isNodeVisible_beyondWindowBottom_returnsFalse() {
        ViewNode node = mockNode(View.VISIBLE, 40, 40);
        assertFalse(BraveAutofillViewStructureParser.isNodeVisible(node, 10, 2000, 1000, 2000));
    }

    @Test
    public void isNodeVisible_unknownWindowBounds_skipsOffWindowCheck() {
        // windowWidth/windowHeight of 0 means "unknown" — the off-window check must not run,
        // since a 0x0 window would otherwise bound every node out.
        ViewNode node = mockNode(View.VISIBLE, 40, 40);
        assertTrue(BraveAutofillViewStructureParser.isNodeVisible(node, -9999, -9999, 0, 0));
    }

    @Test
    public void isNodeVisible_markedInvisibleByHtml_returnsFalse() {
        ViewNode node = mockNode(View.VISIBLE, 100, 40);
        setHtmlVisibility(node, "invisible");
        assertFalse(BraveAutofillViewStructureParser.isNodeVisible(node, 10, 10, 1000, 2000));
    }

    @Test
    public void isNodeVisible_markedVisibleByHtml_returnsTrue() {
        ViewNode node = mockNode(View.VISIBLE, 100, 40);
        setHtmlVisibility(node, "visible");
        assertTrue(BraveAutofillViewStructureParser.isNodeVisible(node, 10, 10, 1000, 2000));
    }

    @Test
    public void isNodeVisible_noHtmlInfo_returnsTrue() {
        // Native apps have no HtmlInfo at all — must not be treated as invisible.
        ViewNode node = mockNode(View.VISIBLE, 100, 40);
        when(node.getHtmlInfo()).thenReturn(null);
        assertTrue(BraveAutofillViewStructureParser.isNodeVisible(node, 10, 10, 1000, 2000));
    }

    // --- findAutofillableFields: hidden ancestors ---

    @Test
    public void findAutofillableFields_visibleField_found() {
        Map<String, AutofillId> fields = findFields(mockContainer(mockField("emailAddress")));
        assertTrue(fields.containsKey(View.AUTOFILL_HINT_EMAIL_ADDRESS));
    }

    @Test
    public void findAutofillableFields_childOfInvisibleParent_skipped() {
        ViewNode parent = mockContainer(mockField("postalAddress"));
        when(parent.getVisibility()).thenReturn(View.INVISIBLE);
        assertTrue(findFields(mockContainer(parent)).isEmpty());
    }

    @Test
    public void findAutofillableFields_childOfGoneParent_skipped() {
        ViewNode parent = mockContainer(mockField("postalAddress"));
        when(parent.getVisibility()).thenReturn(View.GONE);
        assertTrue(findFields(mockContainer(parent)).isEmpty());
    }

    // --- isMarkedInvisibleByHtml ---

    @Test
    public void isMarkedInvisibleByHtml_nullHtmlInfo_returnsFalse() {
        ViewNode node = mock(ViewNode.class);
        when(node.getHtmlInfo()).thenReturn(null);
        assertFalse(BraveAutofillViewStructureParser.isMarkedInvisibleByHtml(node));
    }

    @Test
    public void isMarkedInvisibleByHtml_nullAttributes_returnsFalse() {
        ViewNode node = mock(ViewNode.class);
        HtmlInfo htmlInfo = mock(HtmlInfo.class);
        when(htmlInfo.getAttributes()).thenReturn(null);
        when(node.getHtmlInfo()).thenReturn(htmlInfo);
        assertFalse(BraveAutofillViewStructureParser.isMarkedInvisibleByHtml(node));
    }

    @Test
    public void isMarkedInvisibleByHtml_visibilityInvisible_returnsTrue() {
        ViewNode node = mock(ViewNode.class);
        setHtmlVisibility(node, "invisible");
        assertTrue(BraveAutofillViewStructureParser.isMarkedInvisibleByHtml(node));
    }

    @Test
    public void isMarkedInvisibleByHtml_visibilityVisible_returnsFalse() {
        ViewNode node = mock(ViewNode.class);
        setHtmlVisibility(node, "visible");
        assertFalse(BraveAutofillViewStructureParser.isMarkedInvisibleByHtml(node));
    }

    @Test
    public void isMarkedInvisibleByHtml_noVisibilityAttribute_returnsFalse() {
        ViewNode node = mock(ViewNode.class);
        HtmlInfo htmlInfo = mock(HtmlInfo.class);
        when(htmlInfo.getAttributes())
                .thenReturn(Collections.singletonList(new Pair<String, String>("name", "email")));
        when(node.getHtmlInfo()).thenReturn(htmlInfo);
        assertFalse(BraveAutofillViewStructureParser.isMarkedInvisibleByHtml(node));
    }

    // --- findFocusedNode ---

    private static AssistStructure mockStructureWithWindows(ViewNode... rootNodes) {
        AssistStructure structure = mock(AssistStructure.class);
        when(structure.getWindowNodeCount()).thenReturn(rootNodes.length);
        for (int i = 0; i < rootNodes.length; i++) {
            WindowNode windowNode = mock(WindowNode.class);
            when(windowNode.getRootViewNode()).thenReturn(rootNodes[i]);
            when(structure.getWindowNodeAt(i)).thenReturn(windowNode);
        }
        return structure;
    }

    private static ViewNode mockNodeWithChildren(boolean focused, ViewNode... children) {
        ViewNode node = mock(ViewNode.class);
        when(node.isFocused()).thenReturn(focused);
        when(node.getChildCount()).thenReturn(children.length);
        for (int i = 0; i < children.length; i++) {
            when(node.getChildAt(i)).thenReturn(children[i]);
        }
        return node;
    }

    @Test
    public void findFocusedNode_noWindows_returnsNull() {
        AssistStructure structure = mockStructureWithWindows();
        assertNull(BraveAutofillViewStructureParser.findFocusedNode(structure));
    }

    @Test
    public void findFocusedNode_rootFocused_returnsRoot() {
        ViewNode root = mockNodeWithChildren(/* focused= */ true);
        AssistStructure structure = mockStructureWithWindows(root);
        assertSame(root, BraveAutofillViewStructureParser.findFocusedNode(structure));
    }

    @Test
    public void findFocusedNode_nestedChildFocused_returnsChild() {
        ViewNode child = mockNodeWithChildren(/* focused= */ true);
        ViewNode root = mockNodeWithChildren(/* focused= */ false, child);
        AssistStructure structure = mockStructureWithWindows(root);
        assertSame(child, BraveAutofillViewStructureParser.findFocusedNode(structure));
    }

    @Test
    public void findFocusedNode_rootAndChildBothFocused_prefersChild() {
        // Regression test: a WebView's outer container View can report isFocused() == true
        // simply because it holds real Android input focus, while the specific virtual child
        // node representing the actually-focused HTML field (the one with an AutofillId that
        // matches a classified field) is a descendant of it and is ALSO focused. The more
        // specific descendant must win, not whichever node a parent-first walk reaches first.
        ViewNode child = mockNodeWithChildren(/* focused= */ true);
        ViewNode root = mockNodeWithChildren(/* focused= */ true, child);
        AssistStructure structure = mockStructureWithWindows(root);
        assertSame(child, BraveAutofillViewStructureParser.findFocusedNode(structure));
    }

    @Test
    public void findFocusedNode_grandchildFocused_returnsGrandchild() {
        ViewNode grandchild = mockNodeWithChildren(/* focused= */ true);
        ViewNode child = mockNodeWithChildren(/* focused= */ false, grandchild);
        ViewNode root = mockNodeWithChildren(/* focused= */ false, child);
        AssistStructure structure = mockStructureWithWindows(root);
        assertSame(grandchild, BraveAutofillViewStructureParser.findFocusedNode(structure));
    }

    @Test
    public void findFocusedNode_nothingFocused_returnsNull() {
        ViewNode child = mockNodeWithChildren(/* focused= */ false);
        ViewNode root = mockNodeWithChildren(/* focused= */ false, child);
        AssistStructure structure = mockStructureWithWindows(root);
        assertNull(BraveAutofillViewStructureParser.findFocusedNode(structure));
    }

    @Test
    public void findFocusedNode_secondWindowFocused_returnsNodeFromSecondWindow() {
        ViewNode firstWindowRoot = mockNodeWithChildren(/* focused= */ false);
        ViewNode secondWindowRoot = mockNodeWithChildren(/* focused= */ true);
        AssistStructure structure = mockStructureWithWindows(firstWindowRoot, secondWindowRoot);
        assertSame(secondWindowRoot, BraveAutofillViewStructureParser.findFocusedNode(structure));
    }
}
